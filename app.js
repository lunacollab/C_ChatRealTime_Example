var ws = null;
var currentUser = null;
var currentRoom = 'general';
var currentChatUserId = null;
var users = new Set();

function initWebSocket() {
    try {
        var protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
        var wsUrl = protocol + '//' + window.location.hostname + ':7681';
        
        if (ws && ws.readyState === WebSocket.OPEN) {
            return;
        }
        
        if (ws && ws.readyState !== WebSocket.CLOSED) {
            ws.close();
        }
        
        ws = new WebSocket(wsUrl, 'chat-protocol');
        
        ws.onopen = function() {
            console.log('Connected to server');
            if (currentUser && document.getElementById('chat-messages')) {
                setTimeout(function() {
                    if (ws && ws.readyState === WebSocket.OPEN && currentUser) {
                        loadMessages();
                    }
                }, 100);
            }
        };
        
        ws.onmessage = function(event) {
            try {
                console.log('Received message:', event.data);
                var data = JSON.parse(event.data);
                console.log('Parsed data:', data);
                handleMessage(data);
            } catch (e) {
                console.error('Error parsing message:', e, event.data);
            }
        };
        
        ws.onerror = function(error) {
            console.error('WebSocket error:', error);
        };
        
        ws.onclose = function() {
            console.log('Disconnected from server');
            setTimeout(initWebSocket, 3000);
        };
    } catch (e) {
        console.error('WebSocket init error:', e);
        setTimeout(initWebSocket, 3000);
    }
}

function handleMessage(data) {
    switch(data.type) {
        case 'register_success':
            showError('register-error', 'Registration successful! Please login.', false);
            setTimeout(function() {
                switchToLoginTab();
            }, 1000);
            break;
            
        case 'register_error':
            showError('register-error', data.message || 'Registration failed', true);
            break;
            
        case 'login_success':
            console.log('Login success:', data);
            window.location.href = 'chat.html?user_id=' + data.user_id + '&username=' + encodeURIComponent(data.username);
            break;
            
        case 'login_error':
            console.log('Login error:', data.message);
            showError('login-error', data.message || 'Login failed', true);
            break;
            
        case 'session_restored':
            console.log('Session restored');
            loadMessages();
            break;
            
        case 'messages_loaded':
            displayMessages(data.messages || []);
            break;
            
        case 'message':
            addMessage(data);
            break;
    }
}

function showError(elementId, message, isError) {
    var errorEl = document.getElementById(elementId);
    errorEl.textContent = message;
    errorEl.classList.toggle('show', true);
    if (!isError) {
        errorEl.style.background = '#efe';
        errorEl.style.color = '#3c3';
    } else {
        errorEl.style.background = '#fee';
        errorEl.style.color = '#c33';
    }
    setTimeout(function() {
        errorEl.classList.remove('show');
    }, 3000);
}

function handleRegister() {
    var username = document.getElementById('register-username').value.trim();
    var password = document.getElementById('register-password').value.trim();
    
    if (!username || !password) {
        showError('register-error', 'Please fill in all fields', true);
        return;
    }
    
    if (!ws || ws.readyState !== WebSocket.OPEN) {
        showError('register-error', 'Connecting to server...', true);
        initWebSocket();
        setTimeout(function() {
            if (ws && ws.readyState === WebSocket.OPEN) {
                ws.send(JSON.stringify({
                    type: 'register',
                    username: username,
                    password: password
                }));
            } else {
                showError('register-error', 'Cannot connect to server', true);
            }
        }, 1000);
        return;
    }
    
    ws.send(JSON.stringify({
        type: 'register',
        username: username,
        password: password
    }));
}

function handleLogin() {
    var username = document.getElementById('login-username').value.trim();
    var password = document.getElementById('login-password').value.trim();
    
    if (!username || !password) {
        showError('login-error', 'Please fill in all fields', true);
        return;
    }
    
    if (!ws || ws.readyState !== WebSocket.OPEN) {
        showError('login-error', 'Connecting to server...', true);
        initWebSocket();
        setTimeout(function() {
            if (ws && ws.readyState === WebSocket.OPEN) {
                var loginData = {
                    type: 'login',
                    username: username,
                    password: password
                };
                console.log('Sending login:', loginData);
                ws.send(JSON.stringify(loginData));
            } else {
                showError('login-error', 'Cannot connect to server', true);
            }
        }, 1000);
        return;
    }
    
    var loginData = {
        type: 'login',
        username: username,
        password: password
    };
    console.log('Sending login:', loginData);
    ws.send(JSON.stringify(loginData));
}

function handleLogout() {
    if (ws) {
        ws.close();
    }
    currentUser = null;
    currentRoom = 'general';
    currentChatUserId = null;
    users.clear();
    window.location.href = 'index.html';
}

function switchRoom(roomName) {
    currentRoom = roomName;
    currentChatUserId = null;
    
    var roomBtns = document.querySelectorAll('.room-btn');
    for (var i = 0; i < roomBtns.length; i++) {
        roomBtns[i].classList.remove('active');
    }
    var userBtns = document.querySelectorAll('.user-btn');
    for (var i = 0; i < userBtns.length; i++) {
        userBtns[i].classList.remove('active');
    }
    
    var roomBtn = document.querySelector('[data-room="' + roomName + '"]');
    if (roomBtn) roomBtn.classList.add('active');
    
    if (roomName === 'general') {
        document.getElementById('chat-title').textContent = 'General Room';
    }
    
    loadMessages();
}

function switchToUser(userId, username) {
    currentChatUserId = userId;
    currentRoom = null;
    
    var roomBtns = document.querySelectorAll('.room-btn');
    for (var i = 0; i < roomBtns.length; i++) {
        roomBtns[i].classList.remove('active');
    }
    var userBtns = document.querySelectorAll('.user-btn');
    for (var i = 0; i < userBtns.length; i++) {
        userBtns[i].classList.remove('active');
    }
    
    var userBtn = document.querySelector('[data-user-id="' + userId + '"]');
    if (userBtn) userBtn.classList.add('active');
    document.getElementById('chat-title').textContent = 'Chat with ' + username;
    
    loadMessages();
}

function loadMessages() {
    if (!ws || ws.readyState !== WebSocket.OPEN || !currentUser) return;
    
    var message = {
        type: 'load_messages'
    };
    
    if (currentChatUserId) {
        message.other_user_id = currentChatUserId;
    } else if (currentRoom) {
        message.room_name = currentRoom;
    }
    
    ws.send(JSON.stringify(message));
}

function sendMessage() {
    var input = document.getElementById('message-input');
    var message = input.value.trim();
    
    if (!message || !currentUser) {
        console.log('Cannot send: no message or user');
        return;
    }
    
    if (!ws || ws.readyState !== WebSocket.OPEN) {
        console.log('WebSocket not ready, state:', ws ? ws.readyState : 'null');
        if (!ws || ws.readyState === WebSocket.CLOSED) {
            console.log('Reconnecting WebSocket...');
            initWebSocket();
            setTimeout(function() {
                if (ws && ws.readyState === WebSocket.OPEN) {
                    sendMessage();
                } else {
                    alert('Cannot connect to server. Please try again.');
                }
            }, 1000);
        }
        return;
    }
    
    var data = {
        type: 'send_message',
        message: message
    };
    
    if (currentChatUserId) {
        data.receiver_id = currentChatUserId;
    } else if (currentRoom) {
        data.room_name = currentRoom;
    }
    
    console.log('Sending message:', data);
    ws.send(JSON.stringify(data));
    input.value = '';
}

function displayMessages(messages) {
    var container = document.getElementById('chat-messages');
    container.innerHTML = '';
    
    for (var i = 0; i < messages.length; i++) {
        addMessage(messages[i], false);
    }
    
    container.scrollTop = container.scrollHeight;
}

function addMessage(data, scroll) {
    if (scroll === undefined) scroll = true;
    var container = document.getElementById('chat-messages');
    var isOwn = currentUser && data.sender_id === currentUser.id;
    
    var messageDiv = document.createElement('div');
    messageDiv.className = 'message' + (isOwn ? ' own' : '');
    
    var time = new Date(data.timestamp * 1000);
    var timeStr = time.toLocaleTimeString('en-US', { hour: '2-digit', minute: '2-digit' });
    
    var usernameText = data.username || 'User';
    var messageText = escapeHtml(data.message);
    
    messageDiv.innerHTML = 
        '<div class="message-header">' +
        '<span class="message-username">' + usernameText + '</span>' +
        '</div>' +
        '<div class="message-content">' + messageText + '</div>' +
        '<div class="message-time">' + timeStr + '</div>';
    
    container.appendChild(messageDiv);
    
    if (scroll) {
        container.scrollTop = container.scrollHeight;
    }
}

function escapeHtml(text) {
    var div = document.createElement('div');
    div.textContent = text;
    return div.innerHTML;
}

function addUserToList(userId, username) {
    if (users.has(userId) || !currentUser || userId === currentUser.id) return;
    
    users.add(userId);
    
    var usersList = document.getElementById('users-list');
    var userBtn = document.createElement('button');
    userBtn.className = 'user-btn';
    userBtn.setAttribute('data-user-id', userId);
    userBtn.onclick = function() {
        switchToUser(userId, username);
    };
    
    var avatar = document.createElement('div');
    avatar.className = 'user-avatar';
    avatar.textContent = username.charAt(0).toUpperCase();
    
    var nameSpan = document.createElement('span');
    nameSpan.textContent = username;
    
    userBtn.appendChild(avatar);
    userBtn.appendChild(nameSpan);
    usersList.appendChild(userBtn);
}

function switchToLoginTab() {
    document.getElementById('login-tab').classList.add('active');
    document.getElementById('register-tab').classList.remove('active');
    document.getElementById('login-form').classList.add('active');
    document.getElementById('register-form').classList.remove('active');
}

function switchToRegisterTab() {
    document.getElementById('register-tab').classList.add('active');
    document.getElementById('login-tab').classList.remove('active');
    document.getElementById('register-form').classList.add('active');
    document.getElementById('login-form').classList.remove('active');
}

window.addEventListener('DOMContentLoaded', function() {
    var loginTab = document.getElementById('login-tab');
    var registerTab = document.getElementById('register-tab');
    
    if (loginTab) {
        loginTab.onclick = function(e) {
            e.preventDefault();
            switchToLoginTab();
        };
    }
    
    if (registerTab) {
        registerTab.onclick = function(e) {
            e.preventDefault();
            switchToRegisterTab();
        };
    }
    
    try {
        initWebSocket();
    } catch (e) {
        console.error('WebSocket init error:', e);
    }
});

