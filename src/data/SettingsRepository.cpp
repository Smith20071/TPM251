#include "data/SettingsRepository.h"
#include "utils/InstallationId.h"
#include <algorithm>

bool SettingsRepository::load(AppSettings& out) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT poll_interval_sec, confirm_start, last_user_name, "
        "       last_layout, last_device_id, telemetry_scale, close_action, "
        "       history_depth_days, sound_enabled, sound_duration_sec, sound_volume, "
        "       window_x, window_y, window_width, window_height, "
        "       update_url, update_mode, update_last_check, update_last_run_version, "
        "       update_pending_version, update_pending_changes, telemetry_temp_max, "
        "       telemetry_show_power, installation_id, send_stats, stats_last_sent, "
        "       update_last_run_build, read_attempts "
        "FROM app_settings WHERE id = 1";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return false;
    }

    out.poll_interval_sec = sqlite3_column_int(stmt, 0);
    out.confirm_start     = sqlite3_column_int(stmt, 1) != 0;

    const unsigned char* user = sqlite3_column_text(stmt, 2);
    out.last_user_name = user ? reinterpret_cast<const char*>(user) : "";

    out.last_layout = sqlite3_column_int(stmt, 3);

    if (sqlite3_column_type(stmt, 4) == SQLITE_NULL)
        out.last_device_id = 0;
    else
        out.last_device_id = sqlite3_column_int(stmt, 4);

    out.telemetry_scale = sqlite3_column_int(stmt, 5);

    const unsigned char* ca = sqlite3_column_text(stmt, 6);
    out.close_action = ca ? reinterpret_cast<const char*>(ca) : "tray";

    out.history_depth_days = sqlite3_column_int(stmt, 7);
    out.sound_enabled      = sqlite3_column_int(stmt, 8) != 0;
    out.sound_duration_sec = sqlite3_column_int(stmt, 9);
    out.sound_volume       = sqlite3_column_int(stmt, 10);

    out.window_x      = sqlite3_column_int(stmt, 11);
    out.window_y      = sqlite3_column_int(stmt, 12);
    out.window_width  = sqlite3_column_int(stmt, 13);
    out.window_height = sqlite3_column_int(stmt, 14);

    auto textCol = [&](int idx) -> std::string {
        const unsigned char* t = sqlite3_column_text(stmt, idx);
        return t ? reinterpret_cast<const char*>(t) : "";
    };
    out.update_local_dir = textCol(15);
    // Колонка исторически называлась update_url. Старый URL Яндекс.Диска
    // больше не пользовательская настройка — источники встроены в программу.
    if (out.update_local_dir.compare(0, 7, "http://") == 0 ||
        out.update_local_dir.compare(0, 8, "https://") == 0)
        out.update_local_dir.clear();
    out.update_mode = textCol(16);
    if (out.update_mode != "never" && out.update_mode != "weekly")
        out.update_mode = "start";
    out.update_last_check = sqlite3_column_int64(stmt, 17);
    out.update_last_run_version = textCol(18);
    out.update_pending_version = textCol(19);
    out.update_pending_changes = textCol(20);
    out.telemetry_temp_max = sqlite3_column_int(stmt, 21);
    if (out.telemetry_temp_max <= 0) out.telemetry_temp_max = 1300;
    out.telemetry_show_power = sqlite3_column_int(stmt, 22) != 0;
    out.installation_id = textCol(23);
    out.send_stats = sqlite3_column_int(stmt, 24) != 0;
    out.stats_last_sent = sqlite3_column_int64(stmt, 25);
    out.update_last_run_build = sqlite3_column_int(stmt, 26);
    out.read_attempts = sqlite3_column_int(stmt, 27);
    if (out.read_attempts < 1 || out.read_attempts > 5)
        out.read_attempts = 3;

    sqlite3_finalize(stmt);
    return true;
}

bool SettingsRepository::save(const AppSettings& s) {
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "UPDATE app_settings SET "
        "  poll_interval_sec = ?, confirm_start = ?, last_user_name = ?, "
        "  last_layout = ?, last_device_id = ?, telemetry_scale = ?, close_action = ?, "
        "  history_depth_days = ?, sound_enabled = ?, sound_duration_sec = ?, sound_volume = ?, "
        "  window_x = ?, window_y = ?, window_width = ?, window_height = ?, "
        "  update_url = ?, update_mode = ?, update_last_check = ?, update_last_run_version = ?, "
        "  update_pending_version = ?, update_pending_changes = ?, telemetry_temp_max = ?, "
        "  telemetry_show_power = ?, installation_id = ?, send_stats = ?, "
        "  stats_last_sent = ?, update_last_run_build = ?, read_attempts = ? "
        "WHERE id = 1";

    if (sqlite3_prepare_v2(db_.handle(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        last_error_ = sqlite3_errmsg(db_.handle());
        return false;
    }

    sqlite3_bind_int (stmt, 1, s.poll_interval_sec);
    sqlite3_bind_int (stmt, 2, s.confirm_start ? 1 : 0);
    sqlite3_bind_text(stmt, 3, s.last_user_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 4, s.last_layout);

    if (s.last_device_id > 0)
        sqlite3_bind_int(stmt, 5, s.last_device_id);
    else
        sqlite3_bind_null(stmt, 5);

    sqlite3_bind_int (stmt, 6, s.telemetry_scale);
    sqlite3_bind_text(stmt, 7, s.close_action.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 8, s.history_depth_days);
    sqlite3_bind_int (stmt, 9, s.sound_enabled ? 1 : 0);
    sqlite3_bind_int (stmt, 10, s.sound_duration_sec);
    sqlite3_bind_int (stmt, 11, s.sound_volume);
    sqlite3_bind_int (stmt, 12, s.window_x);
    sqlite3_bind_int (stmt, 13, s.window_y);
    sqlite3_bind_int (stmt, 14, s.window_width);
    sqlite3_bind_int (stmt, 15, s.window_height);
    sqlite3_bind_text(stmt, 16, s.update_local_dir.c_str(), -1, SQLITE_TRANSIENT);
    const std::string mode = (s.update_mode == "never" || s.update_mode == "weekly")
                                 ? s.update_mode : std::string("start");
    sqlite3_bind_text(stmt, 17, mode.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 18, s.update_last_check);
    sqlite3_bind_text(stmt, 19, s.update_last_run_version.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 20, s.update_pending_version.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 21, s.update_pending_changes.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 22, s.telemetry_temp_max);
    sqlite3_bind_int (stmt, 23, s.telemetry_show_power ? 1 : 0);
    sqlite3_bind_text(stmt, 24, s.installation_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (stmt, 25, s.send_stats ? 1 : 0);
    sqlite3_bind_int64(stmt, 26, s.stats_last_sent);
    sqlite3_bind_int  (stmt, 27, s.update_last_run_build);
    sqlite3_bind_int  (stmt, 28, std::max(1, std::min(5, s.read_attempts)));

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!ok) last_error_ = sqlite3_errmsg(db_.handle());
    sqlite3_finalize(stmt);
    return ok;
}

std::string SettingsRepository::ensureInstallationId() {
    AppSettings s;
    if (!load(s)) return std::string();
    if (!s.installation_id.empty()) {
        last_error_.clear();
        return s.installation_id;
    }
    s.installation_id = installation::generateId();
    if (!save(s)) return std::string();
    last_error_.clear();
    return s.installation_id;
}
