#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>
#include <libwebsockets.h>
#include <time.h>
#include <pthread.h>
#include <jansson.h>
#include <openssl/sha.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define MAX_MESSAGE_SIZE 4096
#define MAX_USERNAME_SIZE 64
#define MAX_PASSWORD_SIZE 128

typedef struct session_node {
    struct lws *wsi;
    int user_id;
    char username[MAX_USERNAME_SIZE];
    int authenticated;
    struct session_node *next;
} session_node;

typedef struct {
    struct lws *wsi;
    int user_id;
    char username[MAX_USERNAME_SIZE];
    int authenticated;
} per_session_data;

typedef struct {
    struct lws_context *context;
    sqlite3 *db;
    pthread_mutex_t db_mutex;
    session_node *sessions;
    pthread_mutex_t sessions_mutex;
} server_context;

static server_context *srv_ctx = NULL;

static int callback_http(struct lws *wsi, enum lws_callback_reasons reason,
                        void *user, void *in, size_t len);
static int callback_chat(struct lws *wsi, enum lws_callback_reasons reason,
                        void *user, void *in, size_t len);

static struct lws_protocols protocols[] = {
    {
        "http-only",
        callback_http,
        0,
        0,
    },
    {
        "chat-protocol",
        callback_chat,
        sizeof(per_session_data),
        MAX_MESSAGE_SIZE,
    },
    { NULL, NULL, 0, 0 }
};

static int init_database(sqlite3 **db) {
    int rc = sqlite3_open("chat.db", db);
    if (rc) {
        fprintf(stderr, "Can't open database: %s\n", sqlite3_errmsg(*db));
        return 1;
    }

    char *sql = "CREATE TABLE IF NOT EXISTS users ("
                "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                "username TEXT UNIQUE NOT NULL,"
                "password TEXT NOT NULL,"
                "created_at INTEGER NOT NULL"
                ");"
                "CREATE TABLE IF NOT EXISTS messages ("
                "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                "sender_id INTEGER NOT NULL,"
                "receiver_id INTEGER,"
                "room_name TEXT,"
                "message TEXT NOT NULL,"
                "timestamp INTEGER NOT NULL,"
                "FOREIGN KEY(sender_id) REFERENCES users(id)"
                ");"
                "CREATE INDEX IF NOT EXISTS idx_messages_receiver ON messages(receiver_id);"
                "CREATE INDEX IF NOT EXISTS idx_messages_room ON messages(room_name);"
                "CREATE INDEX IF NOT EXISTS idx_messages_timestamp ON messages(timestamp);";

    char *err_msg = 0;
    rc = sqlite3_exec(*db, sql, 0, 0, &err_msg);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "SQL error: %s\n", err_msg);
        sqlite3_free(err_msg);
        return 1;
    }

    return 0;
}

static char *hash_password(const char *password) {
    static char hash[65];
    unsigned char output[32];
    
    SHA256_CTX ctx;
    SHA256_Init(&ctx);
    SHA256_Update(&ctx, (const unsigned char *)password, strlen(password));
    SHA256_Final(output, &ctx);
    
    for (int i = 0; i < 32; i++) {
        sprintf(hash + (i * 2), "%02x", output[i]);
    }
    hash[64] = '\0';
    
    return hash;
}

static int register_user(sqlite3 *db, const char *username, const char *password, int *user_id) {
    pthread_mutex_lock(&srv_ctx->db_mutex);
    
    char *hashed = hash_password(password);
    time_t now = time(NULL);
    
    sqlite3_stmt *stmt;
    const char *sql = "INSERT INTO users (username, password, created_at) VALUES (?, ?, ?)";
    
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&srv_ctx->db_mutex);
        return 0;
    }
    
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, hashed, -1, SQLITE_STATIC);
    sqlite3_bind_int64(stmt, 3, now);
    
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    
    if (rc == SQLITE_DONE) {
        *user_id = (int)sqlite3_last_insert_rowid(db);
        pthread_mutex_unlock(&srv_ctx->db_mutex);
        return 1;
    }
    
    pthread_mutex_unlock(&srv_ctx->db_mutex);
    return 0;
}

static int authenticate_user(sqlite3 *db, const char *username, const char *password, int *user_id) {
    pthread_mutex_lock(&srv_ctx->db_mutex);
    
    char *hashed = hash_password(password);
    
    sqlite3_stmt *stmt;
    const char *sql = "SELECT id FROM users WHERE username = ? AND password = ?";
    
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&srv_ctx->db_mutex);
        return 0;
    }
    
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, hashed, -1, SQLITE_STATIC);
    
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        *user_id = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
        pthread_mutex_unlock(&srv_ctx->db_mutex);
        return 1;
    }
    
    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&srv_ctx->db_mutex);
    return 0;
}

static void save_message(sqlite3 *db, int sender_id, int receiver_id, const char *room_name, const char *message) {
    pthread_mutex_lock(&srv_ctx->db_mutex);
    
    time_t now = time(NULL);
    
    sqlite3_stmt *stmt;
    const char *sql = "INSERT INTO messages (sender_id, receiver_id, room_name, message, timestamp) VALUES (?, ?, ?, ?, ?)";
    
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&srv_ctx->db_mutex);
        return;
    }
    
    sqlite3_bind_int(stmt, 1, sender_id);
    if (receiver_id > 0) {
        sqlite3_bind_int(stmt, 2, receiver_id);
        sqlite3_bind_null(stmt, 3);
    } else {
        sqlite3_bind_null(stmt, 2);
        sqlite3_bind_text(stmt, 3, room_name, -1, SQLITE_STATIC);
    }
    sqlite3_bind_text(stmt, 4, message, -1, SQLITE_STATIC);
    sqlite3_bind_int64(stmt, 5, now);
    
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    
    pthread_mutex_unlock(&srv_ctx->db_mutex);
}

static void get_user_messages(sqlite3 *db, int user_id, int other_user_id, const char *room_name, json_t *messages_array) {
    pthread_mutex_lock(&srv_ctx->db_mutex);
    
    sqlite3_stmt *stmt;
    const char *sql;
    
    if (other_user_id > 0) {
        sql = "SELECT m.id, m.sender_id, m.receiver_id, m.message, m.timestamp, u.username "
              "FROM messages m JOIN users u ON m.sender_id = u.id "
              "WHERE (m.sender_id = ? AND m.receiver_id = ?) OR (m.sender_id = ? AND m.receiver_id = ?) "
              "ORDER BY m.timestamp ASC";
    } else {
        sql = "SELECT m.id, m.sender_id, m.receiver_id, m.message, m.timestamp, u.username "
              "FROM messages m JOIN users u ON m.sender_id = u.id "
              "WHERE m.room_name = ? "
              "ORDER BY m.timestamp ASC";
    }
    
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&srv_ctx->db_mutex);
        return;
    }
    
    if (other_user_id > 0) {
        sqlite3_bind_int(stmt, 1, user_id);
        sqlite3_bind_int(stmt, 2, other_user_id);
        sqlite3_bind_int(stmt, 3, other_user_id);
        sqlite3_bind_int(stmt, 4, user_id);
    } else {
        sqlite3_bind_text(stmt, 1, room_name, -1, SQLITE_STATIC);
    }
    
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        json_t *msg = json_object();
        json_object_set_new(msg, "id", json_integer(sqlite3_column_int(stmt, 0)));
        json_object_set_new(msg, "sender_id", json_integer(sqlite3_column_int(stmt, 1)));
        json_object_set_new(msg, "receiver_id", json_integer(sqlite3_column_int(stmt, 2) > 0 ? sqlite3_column_int(stmt, 2) : 0));
        json_object_set_new(msg, "message", json_string((const char *)sqlite3_column_text(stmt, 4)));
        json_object_set_new(msg, "timestamp", json_integer(sqlite3_column_int64(stmt, 5)));
        json_object_set_new(msg, "username", json_string((const char *)sqlite3_column_text(stmt, 6)));
        json_array_append_new(messages_array, msg);
    }
    
    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&srv_ctx->db_mutex);
}

static void add_session(struct lws *wsi) {
    if (!srv_ctx) return;
    pthread_mutex_lock(&srv_ctx->sessions_mutex);
    session_node *node = malloc(sizeof(session_node));
    node->wsi = wsi;
    node->user_id = 0;
    node->username[0] = '\0';
    node->authenticated = 0;
    node->next = srv_ctx->sessions;
    srv_ctx->sessions = node;
    pthread_mutex_unlock(&srv_ctx->sessions_mutex);
}

static void remove_session(struct lws *wsi) {
    if (!srv_ctx) return;
    pthread_mutex_lock(&srv_ctx->sessions_mutex);
    session_node **current = &srv_ctx->sessions;
    while (*current) {
        if ((*current)->wsi == wsi) {
            session_node *temp = *current;
            *current = (*current)->next;
            free(temp);
            break;
        }
        current = &(*current)->next;
    }
    pthread_mutex_unlock(&srv_ctx->sessions_mutex);
}

static void update_session(struct lws *wsi, int user_id, const char *username, int authenticated) {
    if (!srv_ctx) return;
    pthread_mutex_lock(&srv_ctx->sessions_mutex);
    session_node *node = srv_ctx->sessions;
    while (node) {
        if (node->wsi == wsi) {
            node->user_id = user_id;
            strncpy(node->username, username, MAX_USERNAME_SIZE - 1);
            node->username[MAX_USERNAME_SIZE - 1] = '\0';
            node->authenticated = authenticated;
            break;
        }
        node = node->next;
    }
    pthread_mutex_unlock(&srv_ctx->sessions_mutex);
}

static void broadcast_to_room(struct lws_context *context, const char *room_name, const char *message, int exclude_user_id) {
    if (!srv_ctx) return;
    pthread_mutex_lock(&srv_ctx->sessions_mutex);
    session_node *node = srv_ctx->sessions;
    while (node) {
        if (node->authenticated && node->user_id != exclude_user_id) {
            unsigned char *buf = malloc(LWS_PRE + strlen(message) + 1);
            memcpy(buf + LWS_PRE, message, strlen(message) + 1);
            lws_write(node->wsi, buf + LWS_PRE, strlen(message), LWS_WRITE_TEXT);
            free(buf);
        }
        node = node->next;
    }
    pthread_mutex_unlock(&srv_ctx->sessions_mutex);
}

static void send_to_user(struct lws_context *context, int user_id, const char *message) {
    if (!srv_ctx) return;
    pthread_mutex_lock(&srv_ctx->sessions_mutex);
    session_node *node = srv_ctx->sessions;
    while (node) {
        if (node->authenticated && node->user_id == user_id) {
            unsigned char *buf = malloc(LWS_PRE + strlen(message) + 1);
            memcpy(buf + LWS_PRE, message, strlen(message) + 1);
            lws_write(node->wsi, buf + LWS_PRE, strlen(message), LWS_WRITE_TEXT);
            free(buf);
            break;
        }
        node = node->next;
    }
    pthread_mutex_unlock(&srv_ctx->sessions_mutex);
}

static int callback_http(struct lws *wsi, enum lws_callback_reasons reason, void *user, void *in, size_t len) {
    switch (reason) {
        case LWS_CALLBACK_HTTP_CONFIRM_UPGRADE:
            {
                const char *protocol = (const char *)in;
                printf("WebSocket upgrade request for protocol: %s\n", protocol ? protocol : "(null)");
                return 0;
            }
            
        case LWS_CALLBACK_HTTP:
            {
                const char *path = (const char *)in;
                char *file_path = NULL;
                const char *content_type = "text/html";
                
                if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
                    file_path = "index.html";
                    content_type = "text/html; charset=utf-8";
                } else if (strcmp(path, "/chat.html") == 0) {
                    file_path = "chat.html";
                    content_type = "text/html; charset=utf-8";
                } else if (strcmp(path, "/style.css") == 0) {
                    file_path = "style.css";
                    content_type = "text/css; charset=utf-8";
                } else if (strcmp(path, "/app.js") == 0) {
                    file_path = "app.js";
                    content_type = "application/javascript; charset=utf-8";
                }
                
                if (file_path) {
                    FILE *fp = fopen(file_path, "rb");
                    if (fp) {
                        fseek(fp, 0, SEEK_END);
                        size_t file_size = ftell(fp);
                        fseek(fp, 0, SEEK_SET);
                        
                        unsigned char *response = malloc(LWS_PRE + file_size + 1024);
                        char *header = (char *)(response + LWS_PRE);
                        int header_len = sprintf(header, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\n\r\n", content_type, file_size);
                        
                        size_t read_size = fread(header + header_len, 1, file_size, fp);
                        fclose(fp);
                        
                        if (read_size == file_size) {
                            lws_write(wsi, response + LWS_PRE, header_len + file_size, LWS_WRITE_HTTP);
                        }
                        free(response);
                        return -1;
                    }
                }
            }
            break;
        default:
            break;
    }
    return 0;
}

static int callback_chat(struct lws *wsi, enum lws_callback_reasons reason, void *user, void *in, size_t len) {
    per_session_data *pss = (per_session_data *)user;
    
    switch (reason) {
        case LWS_CALLBACK_ESTABLISHED:
            printf("WebSocket connection established\n");
            pss->user_id = 0;
            pss->username[0] = '\0';
            pss->authenticated = 0;
            add_session(wsi);
            break;
            
        case LWS_CALLBACK_RECEIVE:
            if (!srv_ctx || !srv_ctx->db) break;
            
            char buffer[MAX_MESSAGE_SIZE + 1];
            memcpy(buffer, in, len);
            buffer[len] = '\0';
            
            json_error_t error;
            json_t *root = json_loads(buffer, 0, &error);
            if (!root) break;
            
            json_t *type_obj = json_object_get(root, "type");
            if (!type_obj) {
                json_decref(root);
                break;
            }
            
            const char *type = json_string_value(type_obj);
            
            if (strcmp(type, "restore_session") == 0) {
                json_t *user_id_obj = json_object_get(root, "user_id");
                json_t *username_obj = json_object_get(root, "username");
                
                if (user_id_obj && username_obj) {
                    int user_id = json_integer_value(user_id_obj);
                    const char *username = json_string_value(username_obj);
                    
                    sqlite3_stmt *stmt;
                    const char *sql = "SELECT id FROM users WHERE id = ? AND username = ?";
                    int rc = sqlite3_prepare_v2(srv_ctx->db, sql, -1, &stmt, NULL);
                    if (rc == SQLITE_OK) {
                        sqlite3_bind_int(stmt, 1, user_id);
                        sqlite3_bind_text(stmt, 2, username, -1, SQLITE_STATIC);
                        rc = sqlite3_step(stmt);
                        if (rc == SQLITE_ROW) {
                            pss->user_id = user_id;
                            strncpy(pss->username, username, MAX_USERNAME_SIZE - 1);
                            pss->username[MAX_USERNAME_SIZE - 1] = '\0';
                            pss->authenticated = 1;
                            update_session(wsi, user_id, username, 1);
                            
                            json_t *response = json_object();
                            json_object_set_new(response, "type", json_string("session_restored"));
                            char *response_str = json_dumps(response, 0);
                            size_t response_len = strlen(response_str);
                            unsigned char *buf = malloc(LWS_PRE + response_len + 1);
                            if (buf) {
                                memcpy(buf + LWS_PRE, response_str, response_len);
                                lws_write(wsi, buf + LWS_PRE, response_len, LWS_WRITE_TEXT);
                                free(buf);
                            }
                            free(response_str);
                            json_decref(response);
                        }
                        sqlite3_finalize(stmt);
                    }
                }
                json_decref(root);
                break;
            }
            
            if (strcmp(type, "register") == 0) {
                json_t *username_obj = json_object_get(root, "username");
                json_t *password_obj = json_object_get(root, "password");
                
                if (username_obj && password_obj) {
                    const char *username = json_string_value(username_obj);
                    const char *password = json_string_value(password_obj);
                    
                    int user_id = 0;
                    if (register_user(srv_ctx->db, username, password, &user_id)) {
                        json_t *response = json_object();
                        json_object_set_new(response, "type", json_string("register_success"));
                        json_object_set_new(response, "message", json_string("Registration successful"));
                        char *response_str = json_dumps(response, 0);
                        unsigned char *buf = malloc(LWS_PRE + strlen(response_str) + 1);
                        memcpy(buf + LWS_PRE, response_str, strlen(response_str) + 1);
                        lws_write(wsi, buf + LWS_PRE, strlen(response_str), LWS_WRITE_TEXT);
                        free(buf);
                        free(response_str);
                        json_decref(response);
                    } else {
                        json_t *response = json_object();
                        json_object_set_new(response, "type", json_string("register_error"));
                        json_object_set_new(response, "message", json_string("Username already exists"));
                        char *response_str = json_dumps(response, 0);
                        unsigned char *buf = malloc(LWS_PRE + strlen(response_str) + 1);
                        memcpy(buf + LWS_PRE, response_str, strlen(response_str) + 1);
                        lws_write(wsi, buf + LWS_PRE, strlen(response_str), LWS_WRITE_TEXT);
                        free(buf);
                        free(response_str);
                        json_decref(response);
                    }
                }
            }
            else if (strcmp(type, "login") == 0) {
                json_t *username_obj = json_object_get(root, "username");
                json_t *password_obj = json_object_get(root, "password");
                
                if (username_obj && password_obj) {
                    const char *username = json_string_value(username_obj);
                    const char *password = json_string_value(password_obj);
                    
                    int user_id = 0;
                    if (authenticate_user(srv_ctx->db, username, password, &user_id)) {
                        pss->user_id = user_id;
                        strncpy(pss->username, username, MAX_USERNAME_SIZE - 1);
                        pss->username[MAX_USERNAME_SIZE - 1] = '\0';
                        pss->authenticated = 1;
                        update_session(wsi, user_id, username, 1);
                        
                        json_t *response = json_object();
                        json_object_set_new(response, "type", json_string("login_success"));
                        json_object_set_new(response, "user_id", json_integer(user_id));
                        json_object_set_new(response, "username", json_string(username));
                        char *response_str = json_dumps(response, 0);
                        size_t response_len = strlen(response_str);
                        unsigned char *buf = malloc(LWS_PRE + response_len + 1);
                        if (buf) {
                            memcpy(buf + LWS_PRE, response_str, response_len);
                            int n = lws_write(wsi, buf + LWS_PRE, response_len, LWS_WRITE_TEXT);
                            if (n < 0) {
                                printf("Error writing login_success response: %d\n", n);
                            }
                            free(buf);
                        }
                        free(response_str);
                        json_decref(response);
                    } else {
                        json_t *response = json_object();
                        json_object_set_new(response, "type", json_string("login_error"));
                        json_object_set_new(response, "message", json_string("Invalid username or password"));
                        char *response_str = json_dumps(response, 0);
                        size_t response_len = strlen(response_str);
                        unsigned char *buf = malloc(LWS_PRE + response_len + 1);
                        if (buf) {
                            memcpy(buf + LWS_PRE, response_str, response_len);
                            int n = lws_write(wsi, buf + LWS_PRE, response_len, LWS_WRITE_TEXT);
                            if (n < 0) {
                                printf("Error writing login_error response: %d\n", n);
                            }
                            free(buf);
                        }
                        free(response_str);
                        json_decref(response);
                    }
                }
            }
            else if (strcmp(type, "load_messages") == 0 && pss->authenticated) {
                json_t *other_user_id_obj = json_object_get(root, "other_user_id");
                json_t *room_name_obj = json_object_get(root, "room_name");
                
                int other_user_id = 0;
                const char *room_name = NULL;
                
                if (other_user_id_obj) {
                    other_user_id = json_integer_value(other_user_id_obj);
                }
                if (room_name_obj) {
                    room_name = json_string_value(room_name_obj);
                }
                
                json_t *messages_array = json_array();
                get_user_messages(srv_ctx->db, pss->user_id, other_user_id, room_name, messages_array);
                
                json_t *response = json_object();
                json_object_set_new(response, "type", json_string("messages_loaded"));
                json_object_set_new(response, "messages", messages_array);
                char *response_str = json_dumps(response, 0);
                unsigned char *buf = malloc(LWS_PRE + strlen(response_str) + 1);
                memcpy(buf + LWS_PRE, response_str, strlen(response_str) + 1);
                lws_write(wsi, buf + LWS_PRE, strlen(response_str), LWS_WRITE_TEXT);
                free(buf);
                free(response_str);
                json_decref(response);
            }
            else if (strcmp(type, "send_message") == 0 && pss->authenticated) {
                json_t *message_obj = json_object_get(root, "message");
                json_t *receiver_id_obj = json_object_get(root, "receiver_id");
                json_t *room_name_obj = json_object_get(root, "room_name");
                
                if (message_obj) {
                    const char *message = json_string_value(message_obj);
                    int receiver_id = 0;
                    const char *room_name = NULL;
                    
                    if (receiver_id_obj) {
                        receiver_id = json_integer_value(receiver_id_obj);
                    }
                    if (room_name_obj) {
                        room_name = json_string_value(room_name_obj);
                    }
                    
                    save_message(srv_ctx->db, pss->user_id, receiver_id, room_name, message);
                    
                    json_t *response = json_object();
                    json_object_set_new(response, "type", json_string("message"));
                    json_object_set_new(response, "sender_id", json_integer(pss->user_id));
                    json_object_set_new(response, "receiver_id", json_integer(receiver_id));
                    json_object_set_new(response, "room_name", room_name ? json_string(room_name) : json_null());
                    json_object_set_new(response, "message", json_string(message));
                    json_object_set_new(response, "username", json_string(pss->username));
                    json_object_set_new(response, "timestamp", json_integer(time(NULL)));
                    
                    char *response_str = json_dumps(response, 0);
                    
                    if (receiver_id > 0) {
                        send_to_user(lws_get_context(wsi), receiver_id, response_str);
                    } else if (room_name) {
                        broadcast_to_room(lws_get_context(wsi), room_name, response_str, pss->user_id);
                    }
                    
                    unsigned char *buf = malloc(LWS_PRE + strlen(response_str) + 1);
                    memcpy(buf + LWS_PRE, response_str, strlen(response_str) + 1);
                    lws_write(wsi, buf + LWS_PRE, strlen(response_str), LWS_WRITE_TEXT);
                    free(buf);
                    free(response_str);
                    json_decref(response);
                }
            }
            
            json_decref(root);
            break;
            
        case LWS_CALLBACK_CLOSED:
            remove_session(wsi);
            break;
            
        default:
            break;
    }
    
    return 0;
}

int main(int argc, char **argv) {
    struct lws_context_creation_info info;
    struct lws_context *context;
    const char *p;
    int n = 0, logs = LLL_USER | LLL_ERR | LLL_WARN | LLL_NOTICE;
    
    memset(&info, 0, sizeof info);
    info.port = 7681;
    info.protocols = protocols;
    info.gid = -1;
    info.uid = -1;
    info.options = LWS_SERVER_OPTION_VALIDATE_UTF8;
    
    if (lws_cmdline_option(argc, (const char **)argv, "-d")) {
        logs = LLL_USER | LLL_ERR | LLL_WARN | LLL_NOTICE | LLL_INFO | LLL_DEBUG;
    }
    lws_set_log_level(logs, NULL);
    
    context = lws_create_context(&info);
    if (!context) {
        fprintf(stderr, "lws init failed\n");
        return 1;
    }
    
    srv_ctx = malloc(sizeof(server_context));
    srv_ctx->context = context;
    srv_ctx->db = NULL;
    srv_ctx->sessions = NULL;
    pthread_mutex_init(&srv_ctx->db_mutex, NULL);
    pthread_mutex_init(&srv_ctx->sessions_mutex, NULL);
    
    if (init_database(&srv_ctx->db)) {
        fprintf(stderr, "Failed to initialize database\n");
        return 1;
    }
    
    printf("Server started on port 7681\n");
    printf("Open http://localhost:7681 in your browser\n");
    
    while (n >= 0) {
        n = lws_service(context, 50);
    }
    
    sqlite3_close(srv_ctx->db);
    pthread_mutex_destroy(&srv_ctx->db_mutex);
    pthread_mutex_destroy(&srv_ctx->sessions_mutex);
    session_node *node = srv_ctx->sessions;
    while (node) {
        session_node *next = node->next;
        free(node);
        node = next;
    }
    free(srv_ctx);
    lws_context_destroy(context);
    
    return 0;
}

