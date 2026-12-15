#include "EngineApi.hpp"
#include "EngineClient.hpp"

#include <stdexcept>
#include <vector>

namespace desktop {

EngineClient::EngineClient(const std::string& stateDirectory)
{
    check(desktop::engineApi().romm_engine_create(
        stateDirectory.c_str(), nullptr, &engine_));
}

EngineClient::~EngineClient()
{
    if (engine_)
        desktop::engineApi().romm_engine_destroy(engine_);
}

void EngineClient::check(romm_result_t result)
{
    if (result != ROMM_OK)
        throw std::runtime_error(desktop::engineApi().romm_result_string(result));
}

bool EngineClient::hasConnection() const
{
    int available = 0;
    check(desktop::engineApi().romm_engine_has_connection(engine_, &available));
    return available != 0;
}

romm_protocol_status_t EngineClient::probe(
    const std::string& server)
{
    romm_protocol_status_t status;
    check(desktop::engineApi().romm_engine_probe_protocol(server.c_str(), &status));
    return status;
}

void EngineClient::testCredentials(
    const std::string& server,
    const std::string& username,
    const std::string& password,
    bool allowHttp)
{
    check(desktop::engineApi().romm_engine_configure_session(
        engine_,
        server.c_str(),
        username.c_str(),
        password.c_str(),
        allowHttp ? 1 : 0));
}

void EngineClient::saveCredentials(
    const std::string& server,
    const std::string& username,
    const std::string& password,
    bool allowHttp)
{
    check(desktop::engineApi().romm_engine_configure(
        engine_,
        server.c_str(),
        username.c_str(),
        password.c_str(),
        allowHttp ? 1 : 0));
}

void EngineClient::connect(bool synchronize)
{
    check(desktop::engineApi().romm_engine_connect(engine_, synchronize ? 1 : 0));
}

void EngineClient::disconnect()
{
    check(desktop::engineApi().romm_engine_disconnect(engine_));
}

bool EngineClient::refresh(bool reuseStaged)
{
    int published = 0;

    check(desktop::engineApi().romm_engine_refresh_catalog(
        engine_, reuseStaged ? 1 : 0, &published));

    return published != 0;
}

std::string EngineClient::getSettings() const
{
    size_t required = 0;

    auto result = desktop::engineApi().romm_engine_get_settings(
        engine_, nullptr, 0, &required);

    if (result != ROMM_ERROR_BUFFER_TOO_SMALL)
        check(result);

    std::vector<char> buffer;

    do {
        buffer.resize(required);

        result = desktop::engineApi().romm_engine_get_settings(
            engine_, buffer.data(),
            buffer.size(), &required);

    } while (result == ROMM_ERROR_BUFFER_TOO_SMALL);

    check(result);

    return std::string(buffer.data());
}

void EngineClient::setSettings(const std::string& json)
{
    check(desktop::engineApi().romm_engine_set_settings(
        engine_, json.c_str()));
}

void EngineClient::resetSettings()
{
    check(desktop::engineApi().romm_engine_reset_settings(engine_));
}

romm_engine_t* EngineClient::nativeHandle() const noexcept
{
    return engine_;
}

}
