# qbotpp
一个基于QQ开放平台聊天机器人的C++实现

## 配置

程序启动时通过 `drogon::app().loadConfigFile("config.yml")` 加载配置，**路径相对于进程工作目录**（可执行文件在 `build/` 下，从仓库根目录运行 `./build/qbotpp` 即可）。

`config.yml` 含凭据，已加入 `.gitignore`，部署时在根目录手工放置并填入真实值。模板如下：

```yaml
app:
  # IO 线程数，0 = CPU 核心数；不写则默认 1
  threads_num: 0
  # 请求体大小上限，默认 1M；媒体图片上传最大 10MB，需要放宽
  client_max_body_size: "16M"
  # 日志级别，仅识别 TRACE / DEBUG / INFO / WARN（大小写敏感），默认 DEBUG
  log:
    log_level: "INFO"

# HTTP 监听：服务 AppVersion 控制器（GET / 返回分支/commit/构建日期）与媒体管理页面（/media-images）
# 127.0.0.1 = 仅本机可达；如需从外部探测版本改为 0.0.0.0
listeners:
  - address: "127.0.0.1"
    port: 8080

# sqlite3 数据库，存 QQ openid <-> OneBot ID 映射（idmap 表，程序启动时自动建表）
db_clients:
  - name: "default"           # getDbClient() 取名为 default 的客户端，必须是这个名字
    rdbms: "sqlite3"
    filename: "idmap.db"      # 相对进程工作目录
    connection_number: 1      # sqlite3 仅支持单连接

plugins:
  # QQ 开放平台机器人实例（必须，且必须最先声明）
  - name: "qbot::Instance"
    config:
      sandbox: false          # true = 沙箱环境，false = 正式环境
      appId: ""               # TODO: QQ 开放平台 appId
      clientSecret: ""        # TODO: QQ 开放平台 clientSecret

  # OneBot v11 桥接实例（必须，依赖 qbot::Instance）
  # 主动连接下列 WS 地址（即 OneBot 实现开启的正向 WS 服务）
  - name: "onebot::Instance"
    dependencies: ["qbot::Instance"]
    config:
      ws_reverse:
        - url: ""             # TODO: 按实际 OneBot 实现（NapCat/Lagrange/go-cqhttp 等）修改
          access_token: ""    # TODO: OneBot 端若设置了 access_token 则填写

  # 媒体图片管理 Web（可选，依赖 qbot::Instance）：页面在 /media-images
  # token 留空 = 不鉴权；设置后接口需 Authorization: Bearer <token>（页面首次访问会提示输入）
  # id_field 为列表中作为删除 id 的字段名（QQ 返回 image_id），留空自动识别
  - name: "qbot::MediaAdmin"
    dependencies: ["qbot::Instance"]
    config:
      token: ""
      id_field: ""

  # 回声调试插件：收到 C2C/群消息后原样回复，默认关闭
  # 需要时取消注释（缩进必须与上面插件条目一致）
  # - name: "qbot::Echo"
  #   dependencies: ["qbot::Instance"]
  #   config: {}
```
