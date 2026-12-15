#pragma once

#include <romm/romm.h>
#include <string>

namespace desktop {

class EngineClient final {
public:
    explicit EngineClient(const std::string& stateDirectory);
    ~EngineClient();

    EngineClient(const EngineClient&) = delete;
    EngineClient& operator=(const EngineClient&) = delete;

    bool hasConnection() const;

    static romm_protocol_status_t probe(
        const std::string& server);

    void testCredentials(
        const std::string& server,
        const std::string& username,
        const std::string& password,
        bool allowHttp);

    void saveCredentials(
        const std::string& server,
        const std::string& username,
        const std::string& password,
        bool allowHttp);

    void connect(bool synchronize = true);
    void disconnect();
    bool refresh(bool reuseStaged = false);

    std::string getSettings() const;
    void setSettings(const std::string& json);
    void resetSettings();

    romm_engine_t* nativeHandle() const noexcept;

private:
    romm_engine_t* engine_ = nullptr;

    static void check(romm_result_t result);
};

}
