# Third-party notices / 第三方许可

The project license applies to the author's own work. Components and portions from other projects remain under their original terms. See the linked copies for copyright and permission notices.

## Windows UI

The liquid-glass rendering code in [ui/src/liquid-glass](ui/src/liquid-glass/) includes and adapts MIT-licensed work. File-level credits are preserved.

| Project | License text |
| --- | --- |
| [bilalgursen/liquid-glass](https://github.com/bilalgursen/liquid-glass) | [MIT](licenses/bilalgursen-liquid-glass.txt) |
| [0kzh/glisse](https://github.com/0kzh/glisse) | [MIT](licenses/0kzh-glisse.txt) |
| [Glass-HQ/liquid-glass](https://github.com/Glass-HQ/liquid-glass) | [MIT](licenses/Glass-HQ-liquid-glass.txt) |
| [iyinchao/liquid-glass-studio](https://github.com/iyinchao/liquid-glass-studio) | [MIT](licenses/iyinchao-liquid-glass-studio.txt) |

Runtime packages are installed from the [npm lockfile](ui/package-lock.json). License notices for this snapshot follow.

| Package | Version | License text |
| --- | --- | --- |
| react | 18.3.1 | [MIT](licenses/npm-react.txt) |
| react-dom | 18.3.1 | [MIT](licenses/npm-react-dom.txt) |
| scheduler | 0.23.2 | [MIT](licenses/npm-scheduler.txt) |
| motion | 12.43.0 | [MIT](licenses/npm-motion.txt) |
| framer-motion | 12.43.0 | [MIT](licenses/npm-framer-motion.txt) |
| motion-dom | 12.43.0 | [MIT](licenses/npm-motion-dom.txt) |
| motion-utils | 12.39.0 | [MIT](licenses/npm-motion-utils.txt) |
| lucide-react | 0.469.0 | [ISC and MIT notices](licenses/npm-lucide-react.txt) |
| js-tokens | 4.0.0 | [MIT](licenses/npm-js-tokens.txt) |
| loose-envify | 1.4.0 | [MIT](licenses/npm-loose-envify.txt) |
| tslib | 2.9.1 | [0BSD](licenses/npm-tslib.txt) |

## Native dependencies

- [nlohmann/json 3.11.3](https://github.com/nlohmann/json/tree/v3.11.3) is fetched during the Windows build. [MIT](licenses/nlohmann-json.txt).
- [Microsoft.Web.WebView2 1.0.2903.40](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.2903.40) and its runtime are subject to Microsoft's own terms. The SDK and runtime binaries are not included in this tree.
- Apple and Microsoft platform frameworks are provided by their respective SDKs and operating systems. Check the applicable terms when distributing builds.

项目自有代码适用仓库根目录的非商业许可。上列第三方组件沿用各自条款。构建时下载的开发工具、系统框架及运行库也受相应许可约束。云库壁纸未随仓库分发。
