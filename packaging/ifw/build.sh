#!/usr/bin/env bash
# Generate one native IFW installer from an already validated standalone archive.
set -euo pipefail
source packaging/common/dependencies.conf

platform=$1
archive=$(realpath "$2")
mkdir -p "$(dirname "$3")"
output=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")
creator=$4
branding=$(realpath "$5")
dependencies=${6:-}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
config=$work/config
package=$work/packages/app.romm.ondemand.desktop
payload=$package/data
meta=$package/meta
mkdir -p "$config" "$payload" "$meta" "$(dirname "$output")"
cp packaging/ifw/{theme.qss,controller.qs} "$config/"
cp packaging/ifw/licenses.ui "$meta/"
cp "$branding"/{logo.png,sidebar.png} "$config/"
cp "$config/logo.png" "$config/window_icon.png"
cp packaging/ifw/maintenance-sidebar.png "$config/maintenance_sidebar"

case "$platform" in
    linux)
        tar -xzf "$archive" -C "$payload"
        target='@HomeDir@/.local/opt/RomM-On-Demand-Desktop'
        program='@TargetDir@/bin/romm-on-demand-desktop'
        mkdir "$payload/installer"
        cp packaging/linux/user-integration.sh "$payload/installer/"
        {
            printf '\nvar linuxDependencyCheck = %s;\n' "$(node -p 'JSON.stringify(require("fs").readFileSync(process.argv[1], "utf8"))' packaging/linux/runtime-dependencies.sh)"
            printf 'var linuxFuseMinimum = "%s";\n' "$LINUX_FUSE3_MIN"
        } >> "$meta/component.qs"
        ;;
    windows)
        unzip -q "$archive" -d "$payload"
        target='@ApplicationsDir@/RomM-On-Demand Desktop'
        program='@TargetDir@/romm-on-demand-desktop.exe'
        mkdir "$payload/installer"
        cp "$dependencies"/{vc_redist.exe,winfsp.msi} "$payload/installer/"
        cp "$dependencies"/{WinFsp.txt,WinFsp-GPL-3.0.txt,Microsoft-Visual-Cpp.txt} "$payload/licenses/"
        cp packaging/windows/runtime-dependencies.ps1 "$payload/installer/"
        printf '\nvar winFspMinimum = "%s";\n' "$WINDOWS_WINFSP_MIN" >> "$meta/component.qs"
        cp "$branding/logo.ico" "$config/logo.ico"
        cp "$branding/logo.ico" "$payload/romm-on-demand-desktop.ico"
        ;;
    macos)
        mkdir "$work/standalone" "$payload/RomM-Installer"
        ditto -x -k "$archive" "$work/standalone"
        cp -R "$work/standalone/licenses" "$payload/RomM-Installer/"
        cp "$work/standalone/source-revisions.txt" "$payload/RomM-Installer/"
        ditto "$work/standalone/RomM-On-Demand Desktop.app" "$payload/RomM-On-Demand Desktop.app"
        printf '\nvar macFuseMinimum = "%s";\n' "$MACOS_MACFUSE_MIN" >> "$meta/component.qs"
        cp "$dependencies/macfuse.pkg" "$payload/RomM-Installer/"
        cp "$work/standalone/RomM-On-Demand Desktop.app/Contents/Resources/RomM.icns" "$config/logo.icns"
        target='/Applications/RomM-On-Demand'
        program='/usr/bin/open'
        ;;
    *) echo "Unsupported installer platform: $platform" >&2; exit 2 ;;
esac

# Use distinct resource names to avoid IFW copy collisions.
case "$platform" in
    macos)
        cp "$config/logo.icns" "$config/application_icon.icns"
        ;;
    windows)
        cp "$config/logo.ico" "$config/application_icon.ico"
        ;;
    linux)
        cp "$config/logo.png" "$config/application_icon.png"
        ;;
esac

# The engine component stages the baseline separately so reinstalling IFW
# never extracts over a compatible existing private engine.
revisions="$payload/source-revisions.txt"
if [[ "$platform" == macos ]]; then revisions="$payload/RomM-Installer/source-revisions.txt"; fi
# Accept Windows CRLF and Unix LF provenance files.
normalized_revisions="$work/source-revisions-normalized.txt"
tr -d '\r' < "$revisions" > "$normalized_revisions"
revisions="$normalized_revisions"

shared_layout=false
if grep -Fxq 'layout=shared-engine-v1' "$revisions"; then
    shared_layout=true
    if [[ "$platform" == windows ]]; then
        target='@HomeDir@/AppData/Local/Programs/RomM-On-Demand Desktop'
    fi
    engine_tag=$(sed -n 's/^engine_tag=//p' "$revisions")
    [[ "$engine_tag" == v1.0.0 ]]
    engine_package="$work/packages/app.romm.ondemand.engine"
    case "$platform" in
        linux) engine_file=lib/libromm.so.1; helper_file=bin/romm-engine-maintenance ;;
        windows) engine_file=romm.dll; helper_file=romm-engine-maintenance.exe ;;
        macos)
            engine_file='RomM-On-Demand Desktop.app/Contents/Frameworks/libromm.1.dylib'
            helper_file='RomM-On-Demand Desktop.app/Contents/MacOS/romm-engine-maintenance'
            ;;
    esac
    [[ -f "$payload/$engine_file" && ! -L "$payload/$engine_file" ]]
    [[ -f "$payload/$helper_file" && ! -L "$payload/$helper_file" ]]
    mkdir -p "$engine_package/data/installer/engine" "$engine_package/meta"
    baseline_file="installer/engine/${engine_file##*/}"
    if [[ "$platform" == macos ]]; then
        # The cold-start baseline is sealed into the application. Dynamic
        # releases go to the per-user engine store through signed maintenance.
        codesign --verify --deep --strict "$payload/RomM-On-Demand Desktop.app"
        cp "$payload/RomM-Installer/licenses/RomM-Engine.txt" "$engine_package/data/installer/engine/"
        baseline_file=$engine_file
    else
        mv "$payload/$engine_file" "$engine_package/data/$baseline_file"
    fi
    printf '\nvar engineHelper = "%s";\nvar engineBaseline = "%s";\n' "$helper_file" "$baseline_file" >> "$meta/component.qs"
    cat > "$engine_package/meta/package.xml" <<XML
<Package>
  <DisplayName>RomM engine dependency</DisplayName>
  <Description>Private application runtime; not a standalone application</Description>
  <Version>${engine_tag#v}</Version>
  <ReleaseDate>$(git show -s --format=%cs HEAD)</ReleaseDate>
  <Default>true</Default>
  <ForcedInstallation>true</ForcedInstallation>
</Package>
XML
    if [[ -n ${IFW_UPDATE_URL:-} || -n ${IFW_REPOSITORY_DIR:-} ]]; then
        echo 'Use signed engine releases with the native maintenance helper.' >&2
        exit 1
    fi
else
    if [[ ${ROMM_ALLOW_LEGACY_IFW:-0} != 1 ]]; then
        echo 'Expected validated shared-engine-v1 standalone payload.' >&2
        exit 1
    fi
fi

license_dir=$payload/licenses
if [[ "$platform" == macos ]]; then license_dir=$payload/RomM-Installer/licenses; fi
cp -R "$branding/ifw-licenses" "$license_dir/Qt-Installer-Framework"
# The desktop owner must supply terms for the desktop code itself.
test -s "$license_dir/Desktop.txt" || {
    echo 'The standalone payload is missing the approved desktop LICENSE.' >&2
    exit 1
}
test -s "$license_dir/RomM-Engine.txt"
notice=$meta/third-party.txt
while IFS= read -r -d '' file; do
    if [[ -f "$file" && "${file##*/}" != Desktop.txt ]]; then
        printf '\n%s\n\n' "${file##*/}" >> "$notice"
        cat "$file" >> "$notice"
    fi
done < <(find "$license_dir" -type f -print0)
cp "$license_dir/Desktop.txt" "$meta/desktop.txt"
node - "$meta" >> "$meta/component.qs" <<'JAVASCRIPT'
const fs = require("fs");
const path = require("path");
const meta = process.argv[2];
for (const [name, file] of [["desktopLicense", "desktop.txt"], ["thirdPartyNotices", "third-party.txt"]]) {
    process.stdout.write("\nvar " + name + " = " + JSON.stringify(fs.readFileSync(path.join(meta, file), "utf8")) + ";\n");
}
JAVASCRIPT
sed 's/"@LinuxDependencyCheck@"/linuxDependencyCheck/; s/"@LinuxFuseMinimum@"/linuxFuseMinimum/'     packaging/ifw/component.qs >> "$meta/component.qs"
version=$(sed -nE 's/^[[:space:]]+VERSION ([0-9]+\.[0-9]+\.[0-9]+)$/\1/p' CMakeLists.txt)
test -n "$version"

cat > "$config/config.xml" <<XML
<Installer>
  <Name>RomM-On-Demand Desktop</Name>
  <Version>$version</Version>
  <Title>RomM-On-Demand Desktop</Title>
  <Publisher>RomM-On-Demand</Publisher>
  <Logo>logo.png</Logo>
  <Watermark>maintenance_sidebar</Watermark>
  <InstallerWindowIcon>window_icon.png</InstallerWindowIcon>
  <InstallerApplicationIcon>application_icon</InstallerApplicationIcon>
  <WizardStyle>Modern</WizardStyle>
  <WizardShowPageList>true</WizardShowPageList>
  <PageListPixmap>sidebar.png</PageListPixmap>
  <StyleSheet>theme.qss</StyleSheet>
  <WizardDefaultWidth>780</WizardDefaultWidth>
  <WizardDefaultHeight>620</WizardDefaultHeight>
  <TitleColor>#e8eaf3</TitleColor>
  <TargetDir>$target</TargetDir>
  <RemoveTargetDir>false</RemoveTargetDir>
  <DisableAuthorizationFallback>true</DisableAuthorizationFallback>
  <StartMenuDir>RomM-On-Demand Desktop</StartMenuDir>
  <MaintenanceToolName>RomM-Maintenance</MaintenanceToolName>
  <TargetConfigurationFile>RomM-Components.xml</TargetConfigurationFile>
  <ControlScript>controller.qs</ControlScript>
  <RunProgram>$program</RunProgram>
  <RunProgramDescription>Launch RomM-On-Demand Desktop</RunProgramDescription>
XML
if [[ "$platform" == macos ]]; then
    printf '%s\n' '  <MaintenanceToolAlias>RomM-On-Demand Desktop Maintenance</MaintenanceToolAlias>' >> "$config/config.xml"
    printf '%s\n' '  <RunProgramArguments><Argument>@TargetDir@/RomM-On-Demand Desktop.app</Argument></RunProgramArguments>' >> "$config/config.xml"
fi
if [[ -n ${IFW_UPDATE_URL:-} ]]; then
    [[ "$IFW_UPDATE_URL" =~ ^https://[A-Za-z0-9._:/-]+$ ]] || {
        echo 'IFW_UPDATE_URL must be an HTTPS repository URL.' >&2
        exit 1
    }
    printf '  <RemoteRepositories><Repository><Url>%s</Url></Repository></RemoteRepositories>\n'         "$IFW_UPDATE_URL" >> "$config/config.xml"
fi
printf '%s\n' '</Installer>' >> "$config/config.xml"

dependency_xml=
if [[ "$shared_layout" == true ]]; then
    dependency_xml='<Dependencies>app.romm.ondemand.engine</Dependencies>'
fi
cat > "$meta/package.xml" <<XML
<Package>
  <DisplayName>RomM-On-Demand Desktop</DisplayName>
  <Description>Applications and runtime files</Description>
  $dependency_xml
  <Version>$version</Version>
  <ReleaseDate>$(git show -s --format=%cs HEAD)</ReleaseDate>
  <Script>component.qs</Script>
  <UserInterfaces><UserInterface>licenses.ui</UserInterface></UserInterfaces>
  <Default>true</Default>
  <ForcedInstallation>true</ForcedInstallation>
  <Licenses>
    <License name="RomM-On-Demand Desktop" file="desktop.txt" />
    <License name="Third-party licenses and notices" file="third-party.txt" />
  </Licenses>
</Package>
XML

if [[ -n ${IFW_REPOSITORY_DIR:-} ]]; then
    "${IFW_REPOGEN:?Set IFW_REPOGEN alongside IFW_REPOSITORY_DIR}"         --archive-format tar.gz -p "$work/packages" "$IFW_REPOSITORY_DIR"
fi
mode=--offline-only
if [[ -n ${IFW_UPDATE_URL:-} ]]; then mode=--hybrid; fi
args=("$mode" --archive-format tar.gz)
if [[ -n ${IFW_TEMPLATE:-} ]]; then args+=(-t "$IFW_TEMPLATE"); fi
"$creator" "${args[@]}" -c "$config/config.xml" -p "$work/packages" "$output"


# Assign product-specific bundle metadata before distribution signing.
if [[ "$platform" == macos ]]; then
    /usr/libexec/PlistBuddy \
        -c "Set :CFBundleIdentifier app.romm.ondemand.desktop.installer" \
        "$output/Contents/Info.plist"
fi
