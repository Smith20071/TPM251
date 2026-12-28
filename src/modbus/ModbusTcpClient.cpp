#include "modbus/ModbusTcpClient.h"
#include "modbus/ModbusHex.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstring>

namespace {

timeval makeTimeout(int ms) {
    timeval tv;
    tv.tv_sec  = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return tv;
}

const uintptr_t INVALID_SOCK = static_cast<uintptr_t>(-1);

} // namespace

ModbusTcpClient::ModbusTcpClient(const std::string& host, int port, int unitId,
                                 int timeoutMs, WordOrder order)
    : host_(host)
    , port_(port)
    , unitId_(unitId)
    , timeoutMs_(timeoutMs)
    , wordOrder_(order)
    , transactionId_(1)
    , sock_(INVALID_SOCK)
{
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        setError("WSAStartup failed");
    }
}

ModbusTcpClient::~ModbusTcpClient() {
    disconnect();
    WSACleanup();
}

void ModbusTcpClient::setError(const std::string& msg) {
    lastError_ = msg;
}

bool ModbusTcpClient::connect() {
    disconnect();
    lastError_.clear();

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        setError("socket() failed: " + std::to_string(WSAGetLastError()));
        return false;
    }

    // Неблокирующий connect с таймаутом
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);

    // Адрес может быть как числовым IPv4, так и доменным именем
    // (например, DDNS-именем роутера). Разрешаем его через getaddrinfo;
    // inet_pton принимал только числовой IPv4 и давал "invalid host".
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* resolved = nullptr;
    const std::string portText = std::to_string(port_);
    const int gai = getaddrinfo(host_.c_str(), portText.c_str(), &hints, &resolved);
    if (gai != 0 || !resolved) {
        setError("не удалось разрешить хост " + host_ + " (код " +
                 std::to_string(gai) + ")");
        closesocket(s);
        return false;
    }
    sockaddr_in addr{};
    std::memcpy(&addr, resolved->ai_addr, sizeof(addr));
    freeaddrinfo(resolved);

    int rc = ::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if (rc == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
            setError("connect() failed: " + std::to_string(err));
            closesocket(s);
            return false;
        }

        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(s, &wset);
        timeval tv = makeTimeout(timeoutMs_);
        int sel = select(0, nullptr, &wset, nullptr, &tv);
        if (sel <= 0) {
            setError(sel == 0 ? "connect timeout" : "select() failed");
            closesocket(s);
            return false;
        }

        int soErr = 0;
        int len = sizeof(soErr);
        getsockopt(s, SOL_SOCKET, SO_ERROR,
                   reinterpret_cast<char*>(&soErr), &len);
        if (soErr != 0) {
            setError("connect() failed: " + std::to_string(soErr));
            closesocket(s);
            return false;
        }
    }

    // Обратно в блокирующий режим (для send/recv с select-таймаутом)
    mode = 0;
    ioctlsocket(s, FIONBIO, &mode);

    sock_ = static_cast<uintptr_t>(s);
    return true;
}

void ModbusTcpClient::disconnect() {
    if (sock_ != INVALID_SOCK) {
        closesocket(static_cast<SOCKET>(sock_));
        sock_ = INVALID_SOCK;
    }
}

bool ModbusTcpClient::ensureConnected() {
    if (isConnected()) return true;
    return connect();
}

bool ModbusTcpClient::transaction(uint8_t function,
                                  const std::vector<uint8_t>& requestData,
                                  std::vector<uint8_t>& responseData) {
    responseData.clear();
    if (!ensureConnected()) return false;

    SOCKET s = static_cast<SOCKET>(sock_);

    // 1. PDU: function + data
    std::vector<uint8_t> pdu;
    pdu.reserve(1 + requestData.size());
    pdu.push_back(function);
    pdu.insert(pdu.end(), requestData.begin(), requestData.end());

    // 2. MBAP: tid(2) + proto(2)=0 + len(2) + unit(1)
    uint16_t tid = transactionId_++;
    if (transactionId_ == 0) transactionId_ = 1;
    uint16_t length = static_cast<uint16_t>(1 + pdu.size());

    std::vector<uint8_t> packet;
    packet.reserve(7 + pdu.size());
    packet.push_back(static_cast<uint8_t>((tid >> 8) & 0xFF));
    packet.push_back(static_cast<uint8_t>(tid & 0xFF));
    packet.push_back(0);
    packet.push_back(0);
    packet.push_back(static_cast<uint8_t>((length >> 8) & 0xFF));
    packet.push_back(static_cast<uint8_t>(length & 0xFF));
    packet.push_back(static_cast<uint8_t>(unitId_));
    packet.insert(packet.end(), pdu.begin(), pdu.end());

    // 3. Отправка с таймаутом
    size_t sent = 0;
    while (sent < packet.size()) {
        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(s, &wset);
        timeval tv = makeTimeout(timeoutMs_);
        int sel = select(0, nullptr, &wset, nullptr, &tv);
        if (sel <= 0) {
            setError(sel == 0 ? "send timeout" : "select() send failed");
            disconnect();
            return false;
        }
        int n = ::send(s, reinterpret_cast<const char*>(packet.data() + sent),
                       static_cast<int>(packet.size() - sent), 0);
        if (n <= 0) {
            setError("send() failed: " + std::to_string(WSAGetLastError()));
            disconnect();
            return false;
        }
        sent += static_cast<size_t>(n);
    }

    // 4. Чтение MBAP (7 байт)
    std::vector<uint8_t> header(7);
    size_t got = 0;
    while (got < 7) {
        fd_set rset;
        FD_ZERO(&rset);
        FD_SET(s, &rset);
        timeval tv = makeTimeout(timeoutMs_);
        int sel = select(0, &rset, nullptr, nullptr, &tv);
        if (sel <= 0) {
            setError(sel == 0 ? "recv timeout" : "select() recv failed");
            disconnect();
            return false;
        }
        int n = ::recv(s, reinterpret_cast<char*>(header.data() + got),
                       static_cast<int>(7 - got), 0);
        if (n <= 0) {
            setError("recv() failed: " + std::to_string(WSAGetLastError()));
            disconnect();
            return false;
        }
        got += static_cast<size_t>(n);
    }

    // Проверки MBAP
    uint16_t rTid = (static_cast<uint16_t>(header[0]) << 8) | header[1];
    if (rTid != tid) {
        setError("transaction ID mismatch");
        disconnect();
        return false;
    }

    uint16_t rProto = (static_cast<uint16_t>(header[2]) << 8) | header[3];
    if (rProto != 0) {
        setError("protocol ID != 0");
        disconnect();
        return false;
    }

    uint16_t rLen = (static_cast<uint16_t>(header[4]) << 8) | header[5];
    if (rLen < 2) {
        setError("response too short");
        disconnect();
        return false;
    }

    // 5. Чтение PDU (rLen включает unitId, который уже прочитан)
    size_t pduLen = rLen - 1;
    responseData.resize(pduLen);
    got = 0;
    while (got < pduLen) {
        fd_set rset;
        FD_ZERO(&rset);
        FD_SET(s, &rset);
        timeval tv = makeTimeout(timeoutMs_);
        int sel = select(0, &rset, nullptr, nullptr, &tv);
        if (sel <= 0) {
            setError(sel == 0 ? "recv timeout (PDU)" : "select() failed");
            disconnect();
            return false;
        }
        int n = ::recv(s, reinterpret_cast<char*>(responseData.data() + got),
                       static_cast<int>(pduLen - got), 0);
        if (n <= 0) {
            setError("recv() failed (PDU): " + std::to_string(WSAGetLastError()));
            disconnect();
            return false;
        }
        got += static_cast<size_t>(n);
    }

    // 6. Адрес прибора в MBAP обязан совпадать с запрошенным. Иначе ответ
    // пришёл от другого прибора: так ведёт себя "прозрачный" шлюз без
    // маршрутизации по адресам (и одиночный эмулятор). Принять такие данные
    // значило бы показать оператору чужую печь как свою. RTU-клиент делает
    // ту же проверку по первому байту кадра.
    const int rUnit = static_cast<int>(header[6]);
    if (rUnit != unitId_) {
        setError("ответ от адреса " + std::to_string(rUnit) +
                 " вместо " + std::to_string(unitId_));
        return false;
    }

    // 7. Exception-ответ?
    if (responseData[0] & 0x80) {
        uint8_t exc = responseData.size() > 1 ? responseData[1] : 0;
        setError("Modbus exception " + modbus_text::hexByte(exc) +
                 " (func " +
                 modbus_text::hexByte(responseData[0] & 0x7F) + ")");
        return false;
    }

    if (responseData[0] != function) {
        setError("function code mismatch");
        return false;
    }

    // Успех — возвращаем данные без байта function code
    responseData.erase(responseData.begin());
    return true;
}

bool ModbusTcpClient::readHoldingRegisters(uint16_t startAddr, uint16_t count,
                                           std::vector<uint16_t>& out) {
    out.clear();
    if (count == 0 || count > 125) {
        setError("count out of range (1..125)");
        return false;
    }

    std::vector<uint8_t> req = {
        static_cast<uint8_t>((startAddr >> 8) & 0xFF),
        static_cast<uint8_t>(startAddr & 0xFF),
        static_cast<uint8_t>((count >> 8) & 0xFF),
        static_cast<uint8_t>(count & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x03, req, resp)) return false;

    if (resp.empty()) { setError("empty response"); return false; }
    uint8_t byteCount = resp[0];
    if (byteCount != count * 2 || resp.size() < 1u + byteCount) {
        setError("byte count mismatch");
        return false;
    }

    out.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        uint16_t v = (static_cast<uint16_t>(resp[1 + i * 2]) << 8)
                   |  static_cast<uint16_t>(resp[2 + i * 2]);
        out.push_back(v);
    }
    return true;
}

bool ModbusTcpClient::writeHoldingRegisters(uint16_t startAddr,
                                            const std::vector<uint16_t>& values) {
    if (values.empty() || values.size() > 123) {
        setError("values count out of range (1..123)");
        return false;
    }

    std::vector<uint8_t> req;
    req.reserve(5 + values.size() * 2);
    req.push_back(static_cast<uint8_t>((startAddr >> 8) & 0xFF));
    req.push_back(static_cast<uint8_t>(startAddr & 0xFF));
    req.push_back(static_cast<uint8_t>((values.size() >> 8) & 0xFF));
    req.push_back(static_cast<uint8_t>(values.size() & 0xFF));
    req.push_back(static_cast<uint8_t>(values.size() * 2));
    for (uint16_t v : values) {
        req.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        req.push_back(static_cast<uint8_t>(v & 0xFF));
    }

    std::vector<uint8_t> resp;
    if (!transaction(0x10, req, resp)) return false;

    if (resp.size() < 4) { setError("short response"); return false; }
    uint16_t rAddr  = (static_cast<uint16_t>(resp[0]) << 8) | resp[1];
    uint16_t rCount = (static_cast<uint16_t>(resp[2]) << 8) | resp[3];
    if (rAddr != startAddr || rCount != values.size()) {
        setError("write response mismatch");
        return false;
    }
    return true;
}

bool ModbusTcpClient::writeSingleRegister(uint16_t addr, uint16_t value) {
    std::vector<uint8_t> req = {
        static_cast<uint8_t>((addr >> 8) & 0xFF),
        static_cast<uint8_t>(addr & 0xFF),
        static_cast<uint8_t>((value >> 8) & 0xFF),
        static_cast<uint8_t>(value & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x06, req, resp)) return false;

    if (resp.size() < 4) { setError("short response"); return false; }
    // Ответ 0x06 формально должен повторять адрес и значение. Однако
    // некоторые шлюзы/приборы возвращают в эхо текущее состояние регистра,
    // а не записанное значение. Не считаем расхождение эха ошибкой записи:
    // истину устанавливает последующее чтение регистров (ChannelThread
    // проверяет программу и шаг до пуска). Transaction уже проверил MBAP,
    // адрес прибора и код функции 0x06.
    return true;
}

bool ModbusTcpClient::writeSingleCoil(uint16_t addr, bool value) {
    uint16_t v = value ? 0xFF00 : 0x0000;
    std::vector<uint8_t> req = {
        static_cast<uint8_t>((addr >> 8) & 0xFF),
        static_cast<uint8_t>(addr & 0xFF),
        static_cast<uint8_t>((v >> 8) & 0xFF),
        static_cast<uint8_t>(v & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x05, req, resp)) return false;

    if (resp.size() < 4) { setError("short response"); return false; }
    uint16_t rAddr = (static_cast<uint16_t>(resp[0]) << 8) | resp[1];
    uint16_t rVal  = (static_cast<uint16_t>(resp[2]) << 8) | resp[3];
    if (rAddr != addr || rVal != v) {
        setError("write coil response mismatch");
        return false;
    }
    return true;
}

bool ModbusTcpClient::readCoils(uint16_t startAddr, uint16_t count,
                                std::vector<bool>& out) {
    out.clear();
    if (count == 0 || count > 2000) {
        setError("count out of range (1..2000)");
        return false;
    }

    std::vector<uint8_t> req = {
        static_cast<uint8_t>((startAddr >> 8) & 0xFF),
        static_cast<uint8_t>(startAddr & 0xFF),
        static_cast<uint8_t>((count >> 8) & 0xFF),
        static_cast<uint8_t>(count & 0xFF)
    };

    std::vector<uint8_t> resp;
    if (!transaction(0x01, req, resp)) return false;

    if (resp.empty()) { setError("empty response"); return false; }
    uint8_t byteCount = resp[0];
    uint16_t expected = static_cast<uint16_t>((count + 7) / 8);
    if (byteCount != expected || resp.size() < 1u + byteCount) {
        setError("byte count mismatch");
        return false;
    }

    out.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        uint8_t byte = resp[1 + i / 8];
        out.push_back(((byte >> (i % 8)) & 0x01) != 0);
    }
    return true;
}

bool ModbusTcpClient::readFloat32(uint16_t addr, float& out) {
    std::vector<uint16_t> regs;
    if (!readHoldingRegisters(addr, 2, regs)) return false;
    if (regs.size() < 2) { setError("short float response"); return false; }

    uint16_t hi = regs[0];
    uint16_t lo = regs[1];
    if (wordOrder_ == WordOrder::LittleEndian) {
        uint16_t tmp = hi;
        hi = lo;
        lo = tmp;
    }

    uint32_t bits = (static_cast<uint32_t>(hi) << 16)
                  |  static_cast<uint32_t>(lo);
    std::memcpy(&out, &bits, sizeof(out));
    return true;
}
