
# QUESTIONS.md (short answers)
See comments in code; design choices: epoll ET for fewer wakeups; handle EAGAIN by loop; slow clients buffered with EPOLLOUT, drop if backlog grows; reconnect in same thread for simplicity.
