# Snake Packaging

Build Release:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Regenerate icons:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build-icons.ps1
```

Build the VS Code `.vsix`:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\vscode-snake\package-vsix.ps1
```

Build the portable ZIP:

```powershell
powershell -ExecutionPolicy Bypass -File .\packaging\package-portable.ps1
```

Build the setup wizard EXE:

```powershell
cmake --build build --config Release --target SnakeSetup
```

Output:

```text
build\Release\Snake-Setup-0.1.3-Windows-x64.exe
```

For local Smart App Control testing, create and trust a current-user development
certificate, then sign the payload executables before packaging and the wizard
after packaging:

```powershell
.\packaging\sign-windows.ps1 -CreateDevelopmentCertificate -Files .\build\Release\SNK.exe,.\build\Release\SnakeIDE.exe
cmake --build build --config Release --target SnakeSetup
.\packaging\sign-windows.ps1 -Files .\build\Release\Snake-Setup-0.1.3-Windows-x64.exe
.\build\Release\Snake-Setup-0.1.3-Windows-x64.exe --verify-payload
```

The development certificate is trusted only for the current Windows user and
must not be presented as public-release trust. Public distribution requires a
certificate rooted in a trust program accepted by Windows Smart App Control.

The setup wizard embeds `build\installer\SnakeSetupPayload.zip`, installs per-user by default, adds Snake to the user PATH, registers `.snk`, creates Start menu shortcuts, and installs the VS Code extension when VS Code is available.

Generate GitHub release metadata:

```powershell
powershell -ExecutionPolicy Bypass -File .\packaging\write-release-metadata.ps1 -CopyVsixToReleases
```

Publish the repo and release when `gh` is installed and authenticated:

```powershell
powershell -ExecutionPolicy Bypass -File .\packaging\publish-github-release.ps1
```
