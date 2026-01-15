
# NETWORK.md (brief)
- Non-blocking sockets + TCP_NODELAY
- Client uses epoll edge-triggered; reads until EAGAIN
- Server buffers slow clients and drops if backlog grows >4MB
