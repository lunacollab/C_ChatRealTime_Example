# Real-time Chat Application

A real-time chat application built with C, WebSockets, and SQLite. Features include user authentication, private messaging, and room-based chat.

## Features

- **User Authentication**: Register and login with secure password hashing (SHA-256)
- **Real-time Messaging**: WebSocket-based communication for instant message delivery
- **Private Chat**: One-on-one messaging between users
- **Room Chat**: Public room for group conversations
- **Message History**: Persistent message storage using SQLite
- **Session Management**: Automatic session restoration on page reload

## Requirements

- CMake 3.15 or higher
- C compiler (GCC, Clang, or MSVC)
- vcpkg (for dependency management)
- Windows, Linux, or macOS

## Dependencies

The project uses vcpkg to manage dependencies:

- **libwebsockets**: WebSocket server implementation
- **openssl**: Cryptographic functions for password hashing
- **jansson**: JSON parsing and generation
- **sqlite3**: Database for message and user storage
- **pthreads**: Threading support (Windows)

## Building

### Windows

1. Install vcpkg and set up the CMake toolchain:
   ```powershell
   git clone https://github.com/Microsoft/vcpkg.git
   cd vcpkg
   .\bootstrap-vcpkg.bat
   ```

2. Configure and build:
   ```powershell
   mkdir build
   cd build
   cmake .. -DCMAKE_TOOLCHAIN_FILE=[path to vcpkg]/scripts/buildsystems/vcpkg.cmake
   cmake --build . --config Release
   ```

3. Run the server:
   ```powershell
   .\Release\ChatServer.exe
   ```

### Linux/macOS

1. Install vcpkg:
   ```bash
   git clone https://github.com/Microsoft/vcpkg.git
   cd vcpkg
   ./bootstrap-vcpkg.sh
   ```

2. Configure and build:
   ```bash
   mkdir build
   cd build
   cmake .. -DCMAKE_TOOLCHAIN_FILE=[path to vcpkg]/scripts/buildsystems/vcpkg.cmake
   make
   ```

3. Run the server:
   ```bash
   ./ChatServer
   ```

## Usage

1. Start the server (default port: 7681)
2. Open `http://localhost:7681` in your web browser
3. Register a new account or login with existing credentials
4. Start chatting in the general room or send private messages to other users

## Project Structure

```
.
├── server.c          # Main server implementation
├── index.html        # Login/Registration page
├── chat.html         # Chat interface
├── app.js            # Client-side JavaScript
├── style.css         # Styling
├── CMakeLists.txt    # CMake build configuration
├── vcpkg.json        # vcpkg dependencies
└── chat.db           # SQLite database (created on first run)
```

## Architecture

- **Server**: C-based WebSocket server using libwebsockets
- **Database**: SQLite for persistent storage of users and messages
- **Client**: HTML/CSS/JavaScript frontend
- **Protocol**: JSON over WebSocket for message exchange

## Security

- Passwords are hashed using SHA-256 before storage
- SQL injection prevention through prepared statements
- Thread-safe database operations using mutexes

## License

MIT License - see LICENSE file for details

## Contributing

Contributions are welcome! Please feel free to submit a Pull Request.

