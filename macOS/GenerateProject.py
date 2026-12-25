#!/usr/bin/env python3
"""Regenerate the checked-in project from the source tree, using only stdlib."""
from pathlib import Path
from hashlib import sha1
import json
root = Path(__file__).resolve().parent
app = root/"RotatingBlack"
proj = root/"Rotating Black.xcodeproj"
proj.mkdir(exist_ok=True)
def uid(key): return sha1(("k12-"+key).encode()).hexdigest()[:24].upper()
def q(value): return json.dumps(value,ensure_ascii=False)
def plist(values): return "( " + ", ".join(values) + (", " if values else "") + ")"
objects = {}
def new(key,isa,props):
    ref=uid(key)
    assert ref not in objects
    objects[ref] = "{ isa = "+isa+"; "+" ".join(k+" = "+v+";" for k,v in props.items())+" };"
    return ref
sources=[]; resources=[]; groups={}
for f in sorted(app.rglob("*.swift"), key=lambda f: f.relative_to(app).as_posix()):
    assert not f.is_symlink()
    path=f.relative_to(app).as_posix()
    ref=new("file:"+path,"PBXFileReference",dict(lastKnownFileType="sourcecode.swift",path=q(path),sourceTree=q("<group>")))
    groups.setdefault(f.parent.name,[]).append(ref)
    sources.append(new("src:"+path,"PBXBuildFile",dict(fileRef=ref)))
for f in sorted((app/"Resources").iterdir(), key=lambda f: f.name):
    if f.name.startswith("."): continue
    filetype = "folder" if f.is_dir() else {".icns":"image.icns",".xcprivacy":"text.xml",".png":"image.png",".pdf":"image.pdf"}.get(f.suffix,"file")
    ref=new("res:"+f.name,"PBXFileReference",dict(lastKnownFileType=filetype,path=q(f.relative_to(app).as_posix()),sourceTree=q("<group>")))
    groups.setdefault("Resources",[]).append(ref)
    resources.append(new("resBuild:"+f.name,"PBXBuildFile",dict(fileRef=ref)))
for name,t in (("Info.plist","text.plist.xml"),("RotatingBlack.entitlements","text.plist.entitlements")):
    groups.setdefault("Configuration",[]).append(new(name,"PBXFileReference",dict(lastKnownFileType=t,path=q(name),sourceTree=q("<group>"))))
codeGroups = [new("group:"+name,"PBXGroup",dict(name=q(name),children=plist(refs),sourceTree=q("<group>"))) for name,refs in groups.items()]
appgroup = new("application","PBXGroup",dict(path="RotatingBlack",children=plist(codeGroups),sourceTree=q("<group>")))
product = new("product","PBXFileReference",dict(explicitFileType="wrapper.application",includeInIndex="0",path=q("Rotating Black.app"),sourceTree="BUILT_PRODUCTS_DIR"))
products = new("products","PBXGroup",dict(name="Products",children=plist([product]),sourceTree=q("<group>")))
main = new("main","PBXGroup",dict(children=plist([appgroup,products]),sourceTree=q("<group>")))
phases = [new("phase:"+kind,"PBX"+kind+"BuildPhase",dict(buildActionMask="2147483647",files=plist(refs),runOnlyForDeploymentPostprocessing="0")) for kind,refs in (("Sources",sources),("Frameworks",[]),("Resources",resources))]
def configs(scope):
    refs=[]
    for mode in ("Debug","Release"):
        debug=mode=="Debug"
        if scope=="project":
            settings=dict(ALWAYS_SEARCH_USER_PATHS="NO",SDKROOT="macosx",MACOSX_DEPLOYMENT_TARGET="14.0",
                SWIFT_VERSION="5.0",CLANG_ENABLE_MODULES="YES",ENABLE_USER_SCRIPT_SANDBOXING="YES",
                SWIFT_OPTIMIZATION_LEVEL="-Onone" if debug else "-O",SWIFT_COMPILATION_MODE="incremental" if debug else "wholemodule",
                SWIFT_ACTIVE_COMPILATION_CONDITIONS="DEBUG $(inherited)" if debug else "$(inherited)",
                DEBUG_INFORMATION_FORMAT="dwarf" if debug else "dwarf-with-dsym",ONLY_ACTIVE_ARCH="YES" if debug else "NO")
        else:
            settings=dict(PRODUCT_NAME="Rotating Black",PRODUCT_BUNDLE_IDENTIFIER="app.k12.rotatingblack.source",
                MARKETING_VERSION="1.0.1",CURRENT_PROJECT_VERSION="6",INFOPLIST_FILE="RotatingBlack/Info.plist",
                GENERATE_INFOPLIST_FILE="NO",ENABLE_HARDENED_RUNTIME="YES",ENABLE_APP_SANDBOX="YES",
                CODE_SIGN_INJECT_BASE_ENTITLEMENTS="YES" if debug else "NO",CODE_SIGN_ENTITLEMENTS="RotatingBlack/RotatingBlack.entitlements",CODE_SIGN_STYLE="Manual",CODE_SIGN_IDENTITY="-",
                LD_RUNPATH_SEARCH_PATHS="$(inherited) @executable_path/../Frameworks",ENABLE_TESTABILITY="YES" if debug else "NO",
                SUPPORTED_PLATFORMS="macosx",COMBINE_HIDPI_IMAGES="YES",SWIFT_EMIT_LOC_STRINGS="NO",SKIP_INSTALL="NO")
        b="{ "+" ".join(k+" = "+q(v)+";" for k,v in settings.items())+" }"
        refs.append(new(scope+mode,"XCBuildConfiguration",dict(name=mode,buildSettings=b)))
    return new(scope+"Configs","XCConfigurationList",dict(buildConfigurations=plist(refs),defaultConfigurationIsVisible="0",defaultConfigurationName="Release"))
target=new("target","PBXNativeTarget",dict(buildConfigurationList=configs("target"),buildPhases=plist(phases),buildRules="()",dependencies="()",name=q("Rotating Black"),productName=q("Rotating Black"),productReference=product,productType=q("com.apple.product-type.application")))
project=new("project","PBXProject",dict(attributes="{ BuildIndependentTargetsInParallel = YES; LastUpgradeCheck = 1600; }",buildConfigurationList=configs("project"),compatibilityVersion=q("Xcode 14.0"),developmentRegion="en",hasScannedForEncodings="0",knownRegions=plist(["en","Base",q("zh-Hans")]),mainGroup=main,productRefGroup=products,projectDirPath=q(""),projectRoot=q(""),targets=plist([target])))
text="// !$*UTF8*$!\n{\n\tarchiveVersion = 1;\n\tclasses = {};\n\tobjectVersion = 56;\n\tobjects = {\n"
text+="".join("\t\t"+ref+" = "+body+"\n" for ref,body in objects.items())+"\t};\n\trootObject = "+project+";\n}\n"
(proj/"project.pbxproj").write_bytes(text.encode("utf-8"))
scheme=proj/"xcshareddata/xcschemes"
scheme.mkdir(parents=True,exist_ok=True)
reference=f'<BuildableReference BuildableIdentifier="primary" BlueprintIdentifier="{target}" BuildableName="Rotating Black.app" BlueprintName="Rotating Black" ReferencedContainer="container:Rotating Black.xcodeproj"/>'
(scheme/"Rotating Black.xcscheme").write_bytes(f"""<?xml version="1.0" encoding="UTF-8"?>
<Scheme LastUpgradeVersion="1600" version="1.7">
  <BuildAction parallelizeBuildables="YES" buildImplicitDependencies="YES">
    <BuildActionEntries><BuildActionEntry buildForTesting="YES" buildForRunning="YES" buildForProfiling="YES" buildForArchiving="YES" buildForAnalyzing="YES">{reference}</BuildActionEntry></BuildActionEntries>
  </BuildAction>
  <TestAction buildConfiguration="Debug" selectedDebuggerIdentifier="Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier="Xcode.DebuggerFoundation.Launcher.LLDB" shouldUseLaunchSchemeArgsEnv="YES"><Testables/></TestAction>
  <LaunchAction buildConfiguration="Debug" selectedDebuggerIdentifier="Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier="Xcode.DebuggerFoundation.Launcher.LLDB" launchStyle="0" useCustomWorkingDirectory="NO" ignoresPersistentStateOnLaunch="NO" debugDocumentVersioning="YES" debugServiceExtension="internal" allowLocationSimulation="NO">
    <BuildableProductRunnable runnableDebuggingMode="0">{reference}</BuildableProductRunnable>
  </LaunchAction>
  <ProfileAction buildConfiguration="Release" shouldUseLaunchSchemeArgsEnv="YES" savedToolIdentifier="" useCustomWorkingDirectory="NO" debugDocumentVersioning="YES">
    <BuildableProductRunnable runnableDebuggingMode="0">{reference}</BuildableProductRunnable>
  </ProfileAction>
  <AnalyzeAction buildConfiguration="Debug"/>
  <ArchiveAction buildConfiguration="Release" revealArchiveInOrganizer="YES"/>
</Scheme>
""".encode("utf-8"))
print("Rotating Black project:",len(sources),"Swift files,",len(resources),"resource entries.")
