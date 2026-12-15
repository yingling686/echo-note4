$ErrorActionPreference="Stop"
Set-Location -LiteralPath $PSScriptRoot
$env:CMAKE_POLICY_VERSION_MINIMUM="3.5"
$env:RUSTFLAGS="--remap-path-prefix=$HOME=USER --remap-path-prefix=$($HOME.Replace('\','/'))=USER"
cargo build --manifest-path ../sdk/Cargo.toml --release --locked --bin bridge
if($LASTEXITCODE){throw "Bridge failed"}
Copy-Item ../sdk/target/release/bridge.exe,../sdk/LICENSE,../sdk/LICENSES/Opus-COPYING.txt,../auth.py,../fetch.py,../schedule.json -Destination . -Force
python -X utf8 prepare.py
if($LASTEXITCODE){throw "Core generation failed"}
python -X utf8 test_desktop.py
if($LASTEXITCODE){throw "Tests failed"}
python -m PyInstaller --noconfirm --clean --onefile --windowed --name EchoNOTE4 --add-data "schedule.json;." --add-binary "bridge.exe;." --add-data "LICENSE;." --add-data "Opus-COPYING.txt;." --log-level WARN ui.py
if($LASTEXITCODE){throw "Build failed"}
Compress-Archive -Path dist/EchoNOTE4.exe,LICENSE,Opus-COPYING.txt,templates.png,*.md -DestinationPath dist/EchoNOTE4-Windows.zip -Force
