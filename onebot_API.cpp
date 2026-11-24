#include "onebot_API.h"
#include <drogon/drogon.h>
#include <spdlog/spdlog.h>
#include <cstdint>
#include <fstream>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include "onebot_Instance.h"
#include "qbot_Instance.h"
#include "qbot_tools.h"
#include "qbot_types.h"
#include <xxhash.h>

constexpr XXH32_hash_t MGID_HASH_SEED = 'mgid';

using namespace std::literals;

static nlohmann::json ref_message(nlohmann::json data)
{
    return { "message_reference", {{"message_id",data["d"]["message_scene"]["ext"].at(data["d"].contains("msg_elements")).get<std::string_view>().substr(sizeof("msg_idx=") - 1)}} };
}

static qbot::Instance* getQBotInstance()
{
    return drogon::app().getPlugin<qbot::Instance>();
}

static onebot::Instance* getOnebotInstance()
{
    return drogon::app().getPlugin<onebot::Instance>();
}

// 解码 CQ 码中的转义字符
static std::string unescape_cq(std::string_view str)
{
    std::string res;
    res.reserve(str.size());
    for (size_t i = 0; i < str.size(); ++i)
    {
        if (str[i] == '&' && i + 4 < str.size() && str.substr(i, 5) == "&#44;")
        {
            res += ',';
            i += 4;
        }
        else if (str[i] == '&' && i + 4 < str.size() && str.substr(i, 5) == "&amp;")
        {
            res += '&';
            i += 4;
        }
        else if (str[i] == '[' && i + 4 < str.size() && str.substr(i, 5) == "&#91;")
        {
            res += '[';
            i += 4;
        }
        else if (str[i] == ']' && i + 4 < str.size() && str.substr(i, 5) == "&#93;")
        {
            res += ']';
            i += 4;
        }
        else
        {
            res += str[i];
        }
    }
    return res;
}

// 解析混合消息为 nlohmann::json 数组
static nlohmann::json parse_cqcode(std::string_view message)
{
    auto result = nlohmann::json::array();

    // 匹配 [CQ:type,key=value,key=value] 的正则表达式
    // C++20 的 std::regex 暂不支持 std::string_view 直接匹配，这里转为 std::match_results 内部迭代
    std::regex cq_regex(R"(\[CQ:([a-zA-Z0-9_\-]+)((?:,[a-zA-Z0-9_\-]+=[^,\]]*)*)\])");
    std::regex param_regex(R"(([a-zA-Z0-9_\-]+)=([^,\]]*))");

    auto s_begin = message.begin();
    auto s_end = message.end();

    std::cmatch match;
    size_t last_pos = 0;

    // 循环匹配所有 CQ 码
    while (std::regex_search(message.data() + last_pos, message.data() + message.size(), match, cq_regex))
    {
        size_t match_pos = last_pos + match.position();

        // 1. 处理 CQ 码之前的纯文本段
        if (match_pos > last_pos)
        {
            std::string_view text_segment = message.substr(last_pos, match_pos - last_pos);
            if (!text_segment.empty())
            {
                result.push_back({
                    {"type", "text"},
                    {"data", {{"text", unescape_cq(text_segment)}}}
                });
            }
        }

        // 2. 处理提取到的 CQ 码
        std::string cq_type = match[1].str();
        std::string params_str = match[2].str();
        auto data_obj = nlohmann::json::object();

        // 解析 CQ 码内部的参数对
        auto params_begin = std::sregex_iterator(params_str.begin(), params_str.end(), param_regex);
        auto params_end = std::sregex_iterator();

        for (std::sregex_iterator i = params_begin; i != params_end; ++i)
        {
            std::smatch param_match = *i;
            std::string key = param_match[1].str();
            std::string value = param_match[2].str();
            data_obj[key] = unescape_cq(value);
        }

        result.push_back({
            {"type", cq_type},
            {"data", data_obj}
        });

        // 更新下一次搜索的起始位置
        last_pos = match_pos + match.length();
    }

    // 3. 处理尾部的纯文本段
    if (last_pos < message.size())
    {
        std::string_view trailing_text = message.substr(last_pos);
        if (!trailing_text.empty())
        {
            result.push_back({
                {"type", "text"},
                {"data", {{"text", unescape_cq(trailing_text)}}}
            });
        }
    }

    return result;
}

template<qbot::SceneType scene>
static drogon::Task<nlohmann::json> getFileInfo(const std::string& url, qbot::FileType type, const std::string& openId)
{
    std::string data;
    if (url.starts_with("file://"))
    {
#ifdef _WIN32
        std::filesystem::path path = url.substr("file:///"sv.length());
#else
        std::filesystem::path path = url.substr("file://"sv.length());
#endif // _WIN32
        auto ifile = std::ifstream(path, std::ios::binary | std::ios::ate);
        if (!ifile)
        {
            co_return{};
        }
        data.resize(ifile.tellg());
        ifile.seekg(0, std::ios::beg);
        ifile.read(data.data(), data.size());
    }
    else if (co_await tools::isIntranet(url))
    {
        auto resp = co_await tools::SendHttpRequestAsync(url, {}, tools::HttpMethodType<drogon::Get>());
        if (resp == nullptr || resp->statusCode() != drogon::k200OK)
        {
            co_return{};
        }
        data.assign(resp->body());
    }
    else if (url.starts_with("base64://"))
    {
        data.assign(drogon::utils::base64Decode(url.substr("base64://"sv.length())));
    }

    if (!data.empty())
    {
        auto name = url.substr(url.find_last_of("/") + 1);
        if constexpr (scene == qbot::c2c)
        {
            nlohmann::json ret = co_await getQBotInstance()->uploadC2CBufferFileAsync(std::move(data), std::move(name), type, openId);
            co_return ret;
        }
        if constexpr (scene == qbot::group)
        {
            nlohmann::json ret = co_await getQBotInstance()->uploadGroupBufferFileAsync(std::move(data), std::move(name), type, openId);
            co_return ret;
        }
    }

    if (url.starts_with("http"))
    {
        if constexpr (scene == qbot::c2c)
        {
            co_return co_await getQBotInstance()->uploadC2CUrlFileAsync(url, type, openId);
        }
        if constexpr (scene == qbot::group)
        {
            co_return co_await getQBotInstance()->uploadGroupUrlFileAsync(url, type, openId);
        }
    }
    co_return{};
}

static constexpr qbot::FileType toFileType(const std::string_view mediaType)
{
    return
        mediaType == "image" ? qbot::picture :
        mediaType == "video" ? qbot::video :
        mediaType == "record" ? qbot::voice : qbot::file;
}

static qbot::MsgType toMsgType(std::string_view messageType)
{
    return 
        messageType == "text" ? qbot::content : 
        messageType == "image" || messageType == "video" || messageType == "record" ? qbot::media :
        messageType == "at" || messageType == "markdown" ? qbot::markdown :
        messageType == "card" ? qbot::card : qbot::content;
}

template <qbot::SceneType scene>
static drogon::Task<nlohmann::json> getMessageContent(const nlohmann::json& segment, const std::string& openId)
{
    auto msg = nlohmann::json{};
    auto type = segment.value("type", "text"sv);
    auto&& data = segment["data"];
    msg["msg_type"] = toMsgType(type);

    if (type == "text")
    {
        msg["content"] = data["text"];
    }
    else if (type == "image" || type == "video" || type == "record")
    {
        auto url = data["file"].get<std::string>();
        msg["media"]["file_info"] = co_await getFileInfo<scene>(url, toFileType(type), openId);
    }
    else if (type == "at")
    {
        msg["markdown"]["content"] = std::format("<qqbot-at-user id=\"{}\"/>", data.value("qq", 0LL));
    }
    else if (type == "markdown" || type == "card")
    {
        msg.merge_patch(nlohmann::json::parse(drogon::utils::base64Decode(data.value("data", std::string_view{}))));
    }
    co_return msg;
}

drogon::Task<nlohmann::json> mergeMessageSegments(const nlohmann::json_abi_v3_12_0::json& segments)
{
    auto ret = nlohmann::json{};
    auto content = std::string{};
    ret["msg_type"] = qbot::markdown;
    for (auto&& segment : segments)
    {
        auto type = segment.value("type", ""sv);
        auto&& data = segment["data"];
        if (type == "text")
        {
            content += segment["data"]["text"];
        }
        else if (type == "image")
        {
            auto url = data.value("file", ""sv);
            if ((url.starts_with("http"sv) && !co_await tools::isIntranet(url)))
            {
                content += std::format(" ![img]({}) ", url);
            }
        }
        else if (type == "at")
        {
            content += std::format("<qqbot-at-user id=\"{}\"/>", data.value("qq", 0LL));
        }
        else if (type == "markdown")
        {
            auto mdData = nlohmann::json::parse(drogon::utils::base64Decode(data.value("data", std::string_view{})));
            content += mdData["markdown"].value("content", ""sv);
            if (mdData.contains("keyboard"))
            {
                ret["keyboard"] = mdData["keyboard"];
            }
        }
        else if (type == "card")
        {
            auto cardData = nlohmann::json::parse(drogon::utils::base64Decode(data.value("data", std::string_view{})));
            auto&& cardContent = cardData["card"]["content"];
            content += std::format(
                "## {}\n{}\n![img]({})\n{}\n",
                cardContent.value("title", ""sv),
                cardContent.value("description", ""sv),
                cardContent.value("pic_url", ""sv),
                cardContent.value("url", ""sv));
        }
        else
        {
            SPDLOG_WARN("{} is ignored !", segment.dump());
        }
    }
    ret["markdown"]["content"] = content;
    co_return ret;
}

template <qbot::SceneType scene>
static drogon::Task<nlohmann::json> parseMessage(const std::string message, const std::string openId)
{
    auto segments = parse_cqcode(message);
    co_return segments.size() == 1
        ? co_await getMessageContent<scene>(segments.front(), openId)
        : co_await mergeMessageSegments(segments);
}

static void setMsgIdOrEventId(nlohmann::json& payload, const std::uint64_t sceneId)
{
    if (auto id = std::uint32_t{}; getOnebotInstance()->tryDequeueCacheId(sceneId, id))
    {
        if (auto eventId = getOnebotInstance()->findAndFetchEventId(id); !eventId.empty())
        {
            payload["event_id"] = eventId;
        }
        else if (auto msgId = getOnebotInstance()->findAndFetchMessageId(id); !msgId.empty())
        {
            payload["msg_id"] = msgId;
        }
    }
}

template <qbot::SceneType type>
static onebot::API::Result sendMessage(uint64_t sceneId, const std::string& message, bool auto_escape)
{
    auto openId = co_await getOnebotInstance()->getOpenIdAsync(sceneId);
    auto payload = co_await parseMessage<type>(message, openId);
    setMsgIdOrEventId(payload, sceneId);
    auto ret = co_await [&]() -> onebot::API::Result {
        if constexpr (type == qbot::c2c)
        {
            co_return co_await getQBotInstance()->sendC2CMessageAsync(payload, openId);
        }
        else if constexpr (type == qbot::group)
        {
            co_return co_await getQBotInstance()->sendGroupMessageAsync(payload, openId);
        }
    }();
    auto openMsgId = ret.value("id", "");
    auto msgId = ::XXH32(openMsgId.data(), openMsgId.size(), MGID_HASH_SEED);
    getOnebotInstance()->cacheMessageId(msgId, openMsgId);
    if constexpr (type == qbot::c2c)
    {
        getOnebotInstance()->mapMessageIdUserId(openMsgId, openId);
    }
    else if constexpr (type == qbot::group)
    {
        getOnebotInstance()->mapMessageIdGroupId(openMsgId, openId);
    }
    co_return {
        {"message_id", msgId},
    };
}

namespace onebot {
    namespace API {
        Result sendPrivateMsg(uint64_t user_id, const std::string& message, bool auto_escape)
        {
            co_return co_await sendMessage<qbot::c2c>(user_id, message, auto_escape);
        }

        Result sendGroupMsg(uint64_t group_id, const std::string& message, bool auto_escape)
        {
            co_return co_await sendMessage<qbot::group>(group_id, message, auto_escape);
        }

        Result sendMsg(std::string message_type, uint64_t user_id, uint64_t group_id, const std::string& message, bool auto_escape)
        {
            if (message_type == "private")
            {
                co_return co_await sendPrivateMsg(user_id, message, auto_escape);
            }
            else if (message_type == "group")
            {
                co_return co_await sendGroupMsg(group_id, message, auto_escape);
            }
            co_return {};
        }

        Result deleteMsg(uint32_t message_id)
        {
            auto openMsgId = getOnebotInstance()->findAndFetchMessageId(message_id);
            if (auto groupId = getOnebotInstance()->findAndFetchGroupId(openMsgId); !groupId.empty())
            {
                co_return co_await getQBotInstance()->deleteGroupMessageAysnc(openMsgId, groupId);
            }
            else if (auto userId = getOnebotInstance()->findAndFetchUserId(openMsgId); !userId.empty())
            {
                co_return co_await getQBotInstance()->deleteC2CMessageAysnc(openMsgId, userId);
            }
            co_return {};
        }

        Result getMsg(uint32_t message_id)
        {
            co_return {};
        }

        Result getForwardMsg(uint32_t id)
        {
            co_return {};
        }

        Result sendLike(uint64_t user_id, uint32_t times)
        {
            co_return {};
        }

        Result setGroupKick(uint64_t group_id, uint64_t user_id, bool reject_add_request)
        {
            co_return {};
        }

        Result setGroupBan(uint64_t group_id, uint64_t user_id, uint32_t duration)
        {
            co_return {};
        }

        Result setGroupAnonymousBan(uint64_t group_id, const std::string& anonymous, const std::string& flag, uint32_t duration)
        {
            co_return {};
        }

        Result setGroupWholeBan(uint64_t group_id, bool enable)
        {
            co_return {};
        }

        Result setGroupAdmin(uint64_t group_id, uint64_t user_id, bool enable)
        {
            co_return {};
        }

        Result setGroupAnonymous(uint64_t group_id, bool enable)
        {
            co_return {};
        }

        Result setGroupCard(uint64_t group_id, uint64_t user_id, const std::string& card)
        {
            co_return {};
        }

        Result setGroupName(uint64_t group_id, const std::string& name)
        {
            co_return {};
        }

        Result setGroupLeave(uint64_t group_id, bool is_dismiss)
        {
            co_return {};
        }

        Result setGroupSpecialTitle(uint64_t group_id, uint64_t user_id, const std::string& special_title, int32_t duration)
        {
            co_return {};
        }

        Result setFriendAddRequest(const std::string& flag, bool approve, const std::string& remark)
        {
            co_return {};
        }

        Result setGroupAddRequest(const std::string& flag, const std::string& sub_type, bool approve, const std::string& reason)
        {
            co_return {};
        }

        Result getLoginInfo()
        {
            co_return {};
        }

        Result getStrangerInfo(uint64_t user_id, bool no_cache)
        {
            co_return {};
        }

        Result getFriendList()
        {
            co_return {};
        }

        Result getGroupInfo(uint64_t group_id, bool no_cache)
        {
            co_return {};
        }

        Result getGroupList()
        {
            co_return {};
        }

        Result getGroupMemberInfo(uint64_t group_id, uint64_t user_id, bool no_cache)
        {
            co_return {};
        }

        Result getGroupMemberList(uint64_t group_id)
        {
            co_return {};
        }

        Result getGroupHonorInfo(uint64_t group_id, const std::string& type)
        {
            co_return {};
        }

        Result getCookies(const std::string& domain)
        {
            co_return {};
        }

        Result getCsrfToken()
        {
            co_return {};
        }

        Result getCredentials(const std::string& domain)
        {
            co_return {};
        }

        Result getRecord(const std::string& file, const std::string& out_format)
        {
            co_return {};
        }

        Result getImage(const std::string& file)
        {
            co_return {};
        }

        Result canSendImage()
        {
            co_return {};
        }

        Result canSendRecord()
        {
            co_return {};
        }

        Result getStatus()
        {
            co_return {};
        }

        Result getVersionInfo()
        {
            co_return {};
        }

        Result setRestart(int delay)
        {
            co_return {};
        }

        Result cleanCache()
        {
            co_return {};
        }
    }
}
