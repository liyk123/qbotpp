#pragma once
#include <drogon/plugins/Plugin.h>
#include <drogon/utils/coroutine.h>
#include <string>

namespace onebot 
{
    class Instance : public drogon::Plugin<Instance>
    {
    public:
        Instance();
        virtual ~Instance();
        void initAndStart(const Json::Value& config) override;
        void shutdown() override;
    public:
        void dispatch(const std::shared_ptr<void> &data) const;
        bool tryDequeueCacheId(const std::uint64_t sceneId, std::uint32_t& id);
        drogon::Task<std::string> getOpenIdAsync(const std::uint64_t sceneId);
        std::string findAndFetchMessageId(const std::uint32_t messageId);
        std::string findAndFetchEventId(const std::uint32_t eventId);
        void mapMessageIdGroupId(const std::string& messageId, const std::string& groupId);
        void mapMessageIdUserId(const std::string& messageId, const std::string& userId);
        struct Impl;
        std::unique_ptr<Impl> m_pImpl;
    };
}
