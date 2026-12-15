#pragma once
#include <drogon/plugins/Plugin.h>
#include <nlohmann/json_fwd.hpp>
#include <drogon/utils/coroutine.h>
#include <fixed_string.hpp>
#include <string>
#include "qbot_types.h"

namespace qbot {

    typedef nlohmann::json(*DispatchAction)(const nlohmann::json& data);

    class Instance : public drogon::Plugin<Instance>
    {
    public:
        Instance();
        virtual ~Instance();
        void initAndStart(const Json::Value& config) override;
        void shutdown() override;
    public:
        std::string getAppId() const;

        template<fixstr::fixed_string type>
        void registerDispatchAction(DispatchAction&& action);

        drogon::Task<nlohmann::json> sendC2CMessageAsync(const nlohmann::json& payload, const std::string& openId) const;

        drogon::Task<nlohmann::json> sendGroupMessageAsync(const nlohmann::json& payload, const std::string& openId) const;

        drogon::Task<nlohmann::json> deleteC2CMessageAysnc(const std::string& messageId, const std::string& openId);

        drogon::Task<nlohmann::json> deleteGroupMessageAysnc(const std::string& messageId, const std::string& openId);

        drogon::Task<nlohmann::json> uploadC2CBufferFileAsync(const std::string& buf, const std::string& name, const FileType type, const std::string& openId);

        drogon::Task<nlohmann::json> uploadGroupBufferFileAsync(const std::string& buf, const std::string& name, const FileType type, const std::string& openId);

        drogon::Task<nlohmann::json> uploadC2CUrlFileAsync(const std::string& url, const FileType type, const std::string& openId) const;

        drogon::Task<nlohmann::json> uploadGroupUrlFileAsync(const std::string& url, const FileType type, const std::string& openId) const;

        drogon::Task<nlohmann::json> uploadMediaImageAsync(const std::string& buf, const std::string& name, const std::string& mimeType);

        drogon::Task<nlohmann::json> getMediaImagesAsync();

        drogon::Task<nlohmann::json> delteMediaImageAsync(const std::string& imageId);

        drogon::Task<nlohmann::json> getGroupAnnouncesAsync(const std::string& groupId);

        struct Impl;
        std::unique_ptr<Impl> m_pImpl;
    private:
        void export_functions();
    };
}
