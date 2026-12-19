# Builds the plugin and names it as ViceHook loads it: target\release\my-plugin.asi
cargo build --release
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Copy-Item target\release\my_plugin.dll target\release\my-plugin.asi -Force
Write-Host "target\release\my-plugin.asi: put it in the mods folder beside ViceHook.dll"
