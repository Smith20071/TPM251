#include "services/DeviceAddress.h"

#include <wx/string.h>

#include <algorithm>
#include <map>

namespace {

wxString toWx(const std::string& s) {
    return wxString::FromUTF8(s.c_str());
}

// «на интерфейсе «Имя»» или «на одной линии», если имя неизвестно.
wxString onLinePhrase(const std::string& connectionName) {
    if (!connectionName.empty())
        return wxString::Format(wxT(" на интерфейсе «%s»"), toWx(connectionName));
    return wxT(" на одной линии");
}

} // namespace

namespace tpm251addr {

std::vector<DeviceAddressConflict> findAddressConflicts(
    const std::vector<Device>& devices, int selfId,
    int connectionId, int addr)
{
    std::vector<DeviceAddressConflict> out;
    if (connectionId <= 0) return out;

    for (const Device& d : devices) {
        if (d.id == selfId) continue;                      // это сама печь
        if (d.connection_id != connectionId) continue;     // другая линия — не конфликт
        if (!tpm251addr::rangesOverlap(d.addr, addr)) continue;

        DeviceAddressConflict c;
        c.device_id = d.id;
        c.name = d.name;
        c.addr = d.addr;
        c.same_address = (d.addr == addr);
        out.push_back(c);
    }
    return out;
}

std::string formatAddressConflictWarning(
    const std::vector<Device>& devices, int selfId,
    int connectionId, int addr, const std::string& connectionName)
{
    const std::vector<DeviceAddressConflict> conflicts =
        findAddressConflicts(devices, selfId, connectionId, addr);
    if (conflicts.empty()) return {};

    wxString s = wxT("Конфликт адресов ТРМ251");
    s += onLinePhrase(connectionName);
    s += wxT(":\n");

    const int selfLast = tpm251addr::lastAddress(addr);
    s += wxString::Format(
        wxT("Базовый адрес %d резервирует диапазон %d–%d (8 адресов). ")
        wxT("Он пересекается с:"),
        addr, addr, selfLast);

    for (const auto& c : conflicts) {
        const int otherLast = tpm251addr::lastAddress(c.addr);
        s += wxString::Format(wxT("\n• «%s» — адрес %d, диапазон %d–%d"),
                              toWx(c.name), c.addr, c.addr, otherLast);
        if (c.same_address) s += wxT(" (адреса совпадают)");
        s += wxT(";");
    }

    s += wxT("\n\nКаждый ТРМ251 занимает 8 адресов (Addr…Addr+7), поэтому по инструкции "
             "(п. 7.10.2) базовые адреса на одной линии задают с шагом 8: "
             "16, 24, 32… Сохранить адрес можно, но обмен с приборами может нарушиться.");
    return s.utf8_string();
}

std::string formatAllAddressConflicts(
    const std::vector<Device>& devices,
    const std::vector<Connection>& connections)
{
    // Печи, участвующие в конфликте, группируем по интерфейсу.
    // Порядок интерфейсов — как печи в списке.
    std::vector<int> order;
    std::map<int, wxString> lines;

    for (const Device& d : devices) {
        if (d.connection_id <= 0) continue;
        if (findAddressConflicts(devices, d.id, d.connection_id, d.addr).empty())
            continue;

        auto it = lines.find(d.connection_id);
        if (it == lines.end()) {
            order.push_back(d.connection_id);
            it = lines.emplace(d.connection_id, wxString()).first;
        }
        wxString& line = it->second;
        if (!line.IsEmpty()) line += wxT(", ");
        line += wxString::Format(wxT("«%s» — %d"), toWx(d.name), d.addr);
    }

    if (order.empty()) return {};

    wxString s;
    for (int connId : order) {
        std::string connName;
        for (const Connection& c : connections) {
            if (c.id == connId) { connName = c.name; break; }
        }

        if (!s.IsEmpty()) s += wxT("\n");
        s += wxT("Конфликт адресов ТРМ251");
        s += onLinePhrase(connName);
        s += wxT(": ") + lines[connId] + wxT(".");
    }

    s += wxT("\nУ некоторых из этих приборов диапазоны адресов пересекаются: "
             "каждый ТРМ251 занимает 8 адресов (Addr…Addr+7). Базовые адреса на "
             "одной линии задают с шагом 8: 16, 24, 32… "
             "(инструкция ТРМ251, п. 7.10.2).");
    return s.utf8_string();
}

std::string addressRuleHint() {
    wxString s = wxT("Каждый ТРМ251 занимает 8 адресов: базовый адрес … базовый + 7. "
                     "На одной линии базовые адреса задают с шагом 8: 16, 24, 32… "
                     "(инструкция ТРМ251, п. 7.10.2).");
    return s.utf8_string();
}

} // namespace tpm251addr
