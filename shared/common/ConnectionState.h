#pragma once

namespace linux2phone {

enum class ConnectionState {
    disconnected,
    discovering,
    connecting,
    connected,
    capturing,
    error
};

} // namespace linux2phone
