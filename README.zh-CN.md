<p align="center"><img src="docs/media/icon.png" width="86" alt="Rotating Black"></p>

<h1 align="center">Rotating Black</h1>

<p align="center"><b>一边落日，一边星河。</b><br>给 Windows 和 macOS 的每一块屏幕，选一幅不同的风景。</p>

<p align="center"><a href="README.md">English</a> · <a href="https://wanghcongcong-lulu.github.io/RotatingBlack/">观看 24 秒概念短片</a> · <a href="https://rotating-black.pages.dev/">官网下载</a> · <a href="NOTICE.md">非商业许可</a></p>

[![两块显示器，一边是映着夕阳的湖面，一边是星空](docs/media/hero.jpg)](https://wanghcongcong-lulu.github.io/RotatingBlack/)

我叫**爱运动的Cc**，做了这款动态壁纸软件。我喜欢在主屏留一片安静的湖面，让副屏的星空慢慢动。也可以把喜欢的几张照片放进播放列表，每隔半小时换一幅风景。

## 用自己的照片试一试

1. 把照片、GIF 或本地视频导入壁纸库。
2. 选中一块屏幕，应用壁纸。再选另一块屏幕，给它设置不同的画面。
3. 挑几张喜欢的图加入轮播，设置切换间隔。想让静态照片动起来，可以在创作中心用画笔涂过水面，把岸边和远山留在原处。

上方图片和[短片](docs/media/film.mp4)是概念演示。短片使用了 AI 辅助制作的场景、程序动画与原创配乐。两端的界面和功能有差异，实际体验以对应版本为准。

## 下载与构建

| 系统 | 官网公开版 | 本仓库客户端源码 |
| --- | --- | --- |
| Windows 10 / 11 x64 | [1.7.6 正式版](https://rotating-black.pages.dev/?platform=windows#get) | 基于 1.7.6 的 [C++20、WebView2 和 React 客户端](docs/BUILD-WINDOWS.md) |
| 支持 Metal 的 macOS 14 及以上 | [1.0.1 RC2 · Build 3](https://rotating-black.pages.dev/?platform=mac#get) | 基于开发版 Build 6 的 [SwiftUI 和 Metal 客户端](macOS/BUILDING.md) |

官网提供夸克和百度网盘入口，下载时可能需要登录。Windows 安装包没有 Authenticode 发布者签名。Mac 公开版为候选版，尚未公证。

本次公开的是经过整理的客户端源码。私有服务、云库封面和壁纸包、打包发布工具未包含在仓库内。可以从自己的本地素材开始体验。Windows 源码已借助缓存依赖通过 Release 编译。Mac 源码已完成静态检查，尚待在 Mac 上用 Xcode 编译和实机验证。

## 从哪里读起

- [Windows 桌面挂载](engine/src/desktop/)与[轮播调度](engine/src/system/PlaylistScheduler.cpp)负责显示器定位和画面切换。
- [Windows 界面](ui/src/)与[创作中心](ui/studio/)包含壁纸库、控制面板和编辑器。
- [Mac 桌面管理](macOS/RotatingBlack/Desktop/)与[渲染模块](macOS/RotatingBlack/Rendering/)负责屏幕识别和场景播放。

欢迎在 [Issues](https://github.com/wanghcongcong-lulu/RotatingBlack/issues) 交流桌面搭配或反馈问题。描述问题时请注明系统版本、屏幕数量和素材类型，截图前请遮挡私人路径与账号信息。

## 项目许可

**源码公开，限非商业使用。** 自有客户端代码采用 [PolyForm Noncommercial 1.0.0](LICENSE.md)。商用需另行获得授权。详见[许可范围与咨询方式](NOTICE.md)和[第三方许可](THIRD_PARTY_NOTICES.md)。品牌、宣传素材及云库壁纸有独立的权利归属。
