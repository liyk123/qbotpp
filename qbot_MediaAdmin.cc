#include "qbot_MediaAdmin.h"
#include "qbot_Instance.h"
#include <drogon/drogon.h>
#include <drogon/MultiPart.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <functional>
#include <string_view>

// 内嵌管理页面：前半段在注入点结束，后半段从 ID_KEYS 赋值语句之后继续
constexpr std::string_view AdminPagePrefix = R"html(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>MediaImage 管理</title>
<style>
body{font-family:system-ui,-apple-system,sans-serif;margin:24px;background:#f7f7f9;color:#222}
h1{font-size:20px;margin:0 0 16px}
.bar{display:flex;gap:10px;align-items:center;margin-bottom:12px;flex-wrap:wrap}
button{padding:6px 14px;cursor:pointer;border:1px solid #ccc;border-radius:4px;background:#fff}
button:hover{background:#f0f0f2}
button.danger{color:#c00}
table{border-collapse:collapse;width:100%;background:#fff;border-radius:6px}
th,td{border:1px solid #e2e2e6;padding:6px 10px;text-align:left;font-size:13px;word-break:break-all}
th{background:#eef1f6}
img.thumb{max-height:64px;display:block;border:1px solid #eee;border-radius:3px;margin-bottom:2px}
.time{color:#888;font-size:12px}
.msg{margin:8px 0;min-height:1.2em;font-size:13px;white-space:pre-wrap}
.empty{color:#888}
</style>
</head>
<body>
<h1>MediaImage 管理</h1>
<div class="bar">
  <input type="file" id="file" accept=".png,.jpg,.jpeg,.gif,.webp">
  <button onclick="upload()">上传</button>
  <button onclick="loadList()">刷新</button>
  <button onclick="clearToken()" class="danger">清除 Token</button>
</div>
<div class="msg" id="msg"></div>
<table><thead id="head"></thead><tbody id="tbody"></tbody></table>
<script>
"use strict";
const MAX_SIZE = 10 * 1024 * 1024;
const ID_KEYS = )html";

constexpr std::string_view AdminPageSuffix = R"html(;
const esc = s => String(s).replace(/[&<>"']/g, c => ({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;","'":"&#39;"}[c]));
const token = () => localStorage.getItem("mediaAdminToken") || "";
const authHeaders = () => token() ? {Authorization: "Bearer " + token()} : {};

async function api(path, opts = {}, retry = true) {
  const resp = await fetch(path, {...opts, headers: {...authHeaders(), ...(opts.headers || {})}});
  if (resp.status === 401 && retry) {
    const t = prompt("请输入管理 Token（config.yml → qbot::MediaAdmin → token）");
    if (t !== null) { localStorage.setItem("mediaAdminToken", t.trim()); return api(path, opts, false); }
  }
  return resp;
}

function showMsg(text, ok = false) {
  const el = document.getElementById("msg");
  el.textContent = text;
  el.style.color = ok ? "#080" : "#c00";
}

function rowId(row) {
  const key = ID_KEYS.find(k => row[k] !== undefined && row[k] !== null);
  return key ? String(row[key]) : "";
}

function cell(v, k) {
  if (v === null || v === undefined) return "";
  const s = String(v);
  if (/^https?:\/\//i.test(s)) {
    const isImg = k === "preview_url" || /\.(png|jpe?g|gif|webp)(\?|$)/i.test(s);
    const img = isImg ? `<img class="thumb" src="${esc(s)}" alt="">` : "";
    return img + `<a href="${esc(s)}" target="_blank" rel="noreferrer">${esc(s)}</a>`;
  }
  if ((k === "created_at" || k === "expires_at") && /^\d{9,}$/.test(s)) {
    return esc(s) + `<br><span class="time">${new Date(Number(s) * 1000).toLocaleString()}</span>`;
  }
  return esc(s);
}

function render(rows) {
  const head = document.getElementById("head"), body = document.getElementById("tbody");
  if (!Array.isArray(rows) || rows.length === 0) {
    head.innerHTML = "";
    body.innerHTML = `<tr><td class="empty">暂无图片</td></tr>`;
    return;
  }
  const keys = [...new Set(rows.flatMap(r => Object.keys(r)))];
  head.innerHTML = "<tr>" + keys.map(k => `<th>${esc(k)}</th>`).join("") + "<th>操作</th></tr>";
  body.innerHTML = rows.map(r =>
    "<tr>" + keys.map(k => `<td>${cell(r[k], k)}</td>`).join("")
    + `<td><button class="danger" onclick="del('${esc(rowId(r))}')">删除</button></td></tr>`
  ).join("");
}

async function loadList() {
  showMsg("加载中…");
  try {
    const resp = await api("/media-images/list");
    const data = await resp.json().catch(() => null);
    if (!resp.ok) { showMsg(`加载失败 [${resp.status}]: ${data?.message ?? JSON.stringify(data)}`); return; }
    render(data);
    if (Array.isArray(data)) showMsg(`共 ${data.length} 张图片`, true);
    else showMsg("加载失败: 响应不是数组 " + JSON.stringify(data));
  } catch (e) { showMsg("加载失败: " + e.message); }
}

async function upload() {
  const f = document.getElementById("file").files[0];
  if (!f) { showMsg("请先选择文件"); return; }
  if (f.size > MAX_SIZE) { showMsg(`文件 ${(f.size / 1048576).toFixed(1)}MB 超过 10MB 上限`); return; }
  const OK_TYPES = new Set(["image/png", "image/jpeg", "image/gif", "image/webp"]);
  if (!OK_TYPES.has(f.type) || !/\.(png|jpe?g|gif|webp)$/i.test(f.name)) {
    showMsg("仅支持 png/jpeg/gif/webp，且文件扩展名需与实际格式一致（QQ 平台要求）"); return;
  }
  showMsg("上传中…");
  const fd = new FormData();
  fd.append("file", f);
  fd.append("contentType", f.type || "");
  try {
    const resp = await api("/media-images/upload", {method: "POST", body: fd});
    const data = await resp.json().catch(() => null);
    if (resp.ok) {
      showMsg("上传成功：" + JSON.stringify(data), true);
      document.getElementById("file").value = "";
      loadList();
    } else {
      showMsg(`上传失败 [${resp.status}]: ${data?.message ?? JSON.stringify(data)}`);
    }
  } catch (e) { showMsg("上传失败: " + e.message); }
}

async function del(id) {
  if (!id) { showMsg("无法确定图片 id（检查 config.yml 的 id_field 设置）"); return; }
  if (!confirm(`确认删除图片 ${id}？删除后无法恢复。`)) return;
  try {
    const resp = await api(`/media-images/${encodeURIComponent(id)}`, {method: "DELETE"});
    const data = await resp.json().catch(() => null);
    if (resp.ok) { showMsg("已删除 " + id, true); loadList(); }
    else showMsg(`删除失败 [${resp.status}]: ${data?.message ?? JSON.stringify(data)}`);
  } catch (e) { showMsg("删除失败: " + e.message); }
}

function clearToken() { localStorage.removeItem("mediaAdminToken"); showMsg("Token 已清除", true); }

loadList();
</script>
</body>
</html>
)html";

namespace
{
    drogon::HttpResponsePtr JsonBody(nlohmann::json data, drogon::HttpStatusCode code = drogon::k200OK)
    {
        auto resp = drogon::HttpResponse::newHttpResponse();
        resp->setStatusCode(code);
        resp->setBody(data.dump());
        resp->setContentTypeCode(drogon::CT_APPLICATION_JSON);
        return resp;
    }

    drogon::HttpResponsePtr JsonError(drogon::HttpStatusCode code, const std::string& message)
    {
        return JsonBody(nlohmann::json{
            {"code", static_cast<int>(code)},
            {"message", message}
        }, code);
    }

    // QQ 开放平台错误响应形如 {"code": <非0>, "message": "..."}，成功响应通常不含 code 字段
    bool IsQBotApiError(const nlohmann::json& data)
    {
        return data.contains("code") && data["code"].is_number() && data["code"] != 0;
    }

    bool Authorized(const drogon::HttpRequestPtr& req, const std::string& token)
    {
        if (token.empty())
        {
            return true;
        }
        return req->getHeader("Authorization") == "Bearer " + token;
    }

    std::string MimeFromExtension(std::string ext)
    {
        for (auto& c : ext)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (ext == "png") return "image/png";
        if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
        if (ext == "gif") return "image/gif";
        if (ext == "webp") return "image/webp";
        if (ext == "bmp") return "image/bmp";
        if (ext == "svg") return "image/svg+xml";
        return "application/octet-stream";
    }

    // 优先使用浏览器在表单里提供的真实 MIME，缺省按文件扩展名推断
    std::string UploadMime(drogon::MultiPartParser& parser, std::string_view fileName)
    {
        auto mime = parser.getParameter<std::string>("contentType");
        if (!mime.empty())
        {
            return mime;
        }
        auto pos = fileName.rfind('.');
        if (pos != std::string_view::npos)
        {
            return MimeFromExtension(std::string{fileName.substr(pos + 1)});
        }
        return "application/octet-stream";
    }

    std::string BuildPage(const std::vector<std::string>& configIdKeys)
    {
        std::vector<std::string> idKeys = configIdKeys;
        for (auto def : {"image_id", "id", "upload_id", "media_id"})
        {
            if (std::find(idKeys.begin(), idKeys.end(), def) == idKeys.end())
            {
                idKeys.emplace_back(def);
            }
        }
        std::string page{AdminPagePrefix};
        page += nlohmann::json(idKeys).dump();
        page += AdminPageSuffix;
        return page;
    }
}

namespace qbot
{
    void MediaAdmin::initAndStart(const Json::Value& config)
    {
        token_ = config.get("token", "").asString();
        std::vector<std::string> idKeys{};
        if (auto idField = config.get("id_field", "").asString(); !idField.empty())
        {
            idKeys.emplace_back(idField);
        }

        // 管理页面（HTML 不含敏感信息，无需鉴权；接口的 token 由页面 JS 输入）
        drogon::app().registerHandler("/media-images",
            [idKeys](const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback)
            {
                auto resp = drogon::HttpResponse::newHttpResponse();
                resp->setBody(BuildPage(idKeys));
                resp->setContentTypeCode(drogon::CT_TEXT_HTML);
                callback(resp);
            },
            {drogon::Get});

        // 图片列表（getMediaImages() 聚合全部分页结果）
        drogon::app().registerHandler("/media-images/list",
            [this](drogon::HttpRequestPtr req) -> drogon::Task<drogon::HttpResponsePtr>
            {
                if (!Authorized(req, token_))
                {
                    co_return JsonError(drogon::k401Unauthorized, "invalid token");
                }
                auto instance = drogon::app().getPlugin<qbot::Instance>();
                if (instance == nullptr)
                {
                    co_return JsonError(drogon::k503ServiceUnavailable, "qbot::Instance not running");
                }
                nlohmann::json data;
                try
                {
                    data = co_await instance->getMediaImagesAsync();
                }
                catch (const std::exception& e)
                {
                    co_return JsonError(drogon::k502BadGateway, e.what());
                }
                if (!data.is_array())
                {
                    co_return JsonError(drogon::k502BadGateway, data.is_null() ? "QQ API returned no image list" : data.dump());
                }
                co_return JsonBody(std::move(data));
            },
            {drogon::Get});

        // 上传：multipart/form-data，文件字段 file，浏览器附带 contentType
        drogon::app().registerHandler("/media-images/upload",
            [this](drogon::HttpRequestPtr req) -> drogon::Task<drogon::HttpResponsePtr>
            {
                if (!Authorized(req, token_))
                {
                    co_return JsonError(drogon::k401Unauthorized, "invalid token");
                }
                auto instance = drogon::app().getPlugin<qbot::Instance>();
                if (instance == nullptr)
                {
                    co_return JsonError(drogon::k503ServiceUnavailable, "qbot::Instance not running");
                }
                drogon::MultiPartParser parser;
                if (parser.parse(req) != 0 || parser.getFiles().empty())
                {
                    co_return JsonError(drogon::k400BadRequest,
                        "expect multipart/form-data with a file field (10MB max, see client_max_body_size)");
                }
                const auto& file = parser.getFiles().front();
                auto data = nlohmann::json{};
                try
                {
                    data = co_await instance->uploadMediaImageAsync(
                        std::string{file.fileContent()}, file.getFileName(),
                        UploadMime(parser, file.getFileName()));
                }
                catch (const std::exception& e)
                {
                    co_return JsonError(drogon::k502BadGateway, e.what());
                }
                if (data.empty())
                {
                    co_return JsonError(drogon::k502BadGateway,
                        "upload failed (over 10MB / format mismatch / quota 100 exceeded ...), check server log for QQ error code");
                }
                if (IsQBotApiError(data))
                {
                    co_return JsonBody(std::move(data), drogon::k502BadGateway);
                }
                co_return JsonBody(std::move(data));
            },
            {drogon::Post});

        // 删除：/media-images/{imageId}
        drogon::app().registerHandler("/media-images/{1}",
            [this](drogon::HttpRequestPtr req, std::string imageId) -> drogon::Task<drogon::HttpResponsePtr>
            {
                if (!Authorized(req, token_))
                {
                    co_return JsonError(drogon::k401Unauthorized, "invalid token");
                }
                auto instance = drogon::app().getPlugin<qbot::Instance>();
                if (instance == nullptr)
                {
                    co_return JsonError(drogon::k503ServiceUnavailable, "qbot::Instance not running");
                }
                if (imageId.empty())
                {
                    co_return JsonError(drogon::k400BadRequest, "imageId is empty");
                }
                nlohmann::json data;
                try
                {
                    data = co_await instance->delteMediaImageAsync(imageId);
                }
                catch (const std::exception& e)
                {
                    co_return JsonError(drogon::k502BadGateway, e.what());
                }
                if (IsQBotApiError(data))
                {
                    co_return JsonBody(std::move(data), drogon::k502BadGateway);
                }
                co_return JsonBody(std::move(data));
            },
            {drogon::Delete});

        LOG_WARN << "[MediaAdmin] init, token auth " << (token_.empty() ? "disabled" : "enabled");
    }

    void MediaAdmin::shutdown()
    {
        LOG_WARN << "[MediaAdmin] down";
    }
}
