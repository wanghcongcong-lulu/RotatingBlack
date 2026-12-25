param(
    [string]$EngineDir = (Split-Path -Parent $PSScriptRoot)
)
$ErrorActionPreference = "Stop"

$wv2Include = Join-Path $EngineDir "third_party\webview2\include"
$wv2Lib = Join-Path $EngineDir "third_party\webview2\lib\x64"
$jsonDir = Join-Path $EngineDir "third_party\nlohmann"

New-Item -ItemType Directory -Force -Path $wv2Include, $wv2Lib, $jsonDir | Out-Null

if (!(Test-Path (Join-Path $wv2Include "WebView2.h")) -or !(Test-Path (Join-Path $wv2Lib "WebView2LoaderStatic.lib"))) {
    Write-Host "Fetching Microsoft.Web.WebView2 NuGet package..."
    $zip = Join-Path $EngineDir "third_party\webview2\webview2.zip"
    $extract = Join-Path $EngineDir "third_party\webview2\extracted"
    Invoke-WebRequest -Uri "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2903.40" -OutFile $zip -UseBasicParsing
    if (Test-Path $extract) { Remove-Item -Recurse -Force $extract }
    Expand-Archive -Path $zip -DestinationPath $extract -Force
    Copy-Item "$extract\build\native\include\*" $wv2Include -Force
    Copy-Item "$extract\build\native\x64\WebView2LoaderStatic.lib" $wv2Lib -Force
    Copy-Item "$extract\build\native\x64\WebView2Loader.dll.lib" $wv2Lib -Force
    Copy-Item "$extract\build\native\x64\WebView2Loader.dll" $wv2Lib -Force
    Remove-Item -Recurse -Force $extract
    Remove-Item -Force $zip
}

if (-not (Test-Path (Join-Path $jsonDir "json.hpp"))) {
    Write-Host "Fetching nlohmann/json.hpp..."
    Invoke-WebRequest -Uri "https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp" -OutFile (Join-Path $jsonDir "json.hpp") -UseBasicParsing
}

Write-Host "Dependencies ready."
