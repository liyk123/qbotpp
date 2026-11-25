#pragma once
#include <drogon/plugins/Plugin.h>
#include <string>

namespace qbot
{
    // 媒体图片管理 Web：内嵌单文件管理页面 + MediaImage 列表/上传/删除 JSON 接口
    // 接口挂在 /media-images 下，依赖 qbot::Instance 导出的三个 API
    // 配置项（config.yml -> plugins -> qbot::MediaAdmin -> config）：
    //   token:    访问令牌，留空 = 不鉴权；设置后接口需 Authorization: Bearer <token>
    //   id_field: 列表里作为删除 id 的字段名；QQ 返回 image_id，留空 = 自动识别
    class MediaAdmin : public drogon::Plugin<MediaAdmin>
    {
    public:
        MediaAdmin() = default;
        virtual ~MediaAdmin() = default;
        void initAndStart(const Json::Value& config) override;
        void shutdown() override;
    private:
        std::string token_{};
    };
}
