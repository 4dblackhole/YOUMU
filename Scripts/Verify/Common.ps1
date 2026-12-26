# 검증 스크립트 공용 설정. 다른 Scripts/Verify 스크립트가 dot-source 합니다.
# - 저장소 루트로 이동하고, 로그 폴더(build/verify)를 만듭니다.
# - cl/msbuild가 PATH에 없으면 vswhere로 찾은 Visual Studio 개발자 환경(x64)을 엽니다.
# - FMOD_ROOT가 비어 있으면 Directory.Build.props와 같은 기본 설치 경로를 씁니다.
# - WinGet으로 설치한 ripgrep(rg)을 PATH에 더합니다(CheckArchitecture.ps1이 사용).
# - 공유 잠금·테스트 음량·빌드 재시도 도우미는 서브모듈 엔진의 Scripts/Verify에 있습니다($script:EngineVerifyDir).
#   엔진 검증(VerifyEngine.ps1)과 같은 잠금 폴더를 씁니다.
# - 창·GPU·소리 시험 앞에서 부르는 Wait-UserApps를 둡니다.
$script:RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $script:RepoRoot
$script:VerifyLogDir = Join-Path $script:RepoRoot 'build\verify'
New-Item -ItemType Directory -Force -Path $script:VerifyLogDir | Out-Null

function Enter-YoumuDevShell {
    if ((Get-Command cl -ErrorAction SilentlyContinue) -and (Get-Command msbuild -ErrorAction SilentlyContinue)) { return }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) { throw 'vswhere.exe가 없습니다. Visual Studio 2022(C++ 데스크톱 워크로드)를 설치하세요.' }
    $install = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $install) { throw 'C++ 도구가 있는 Visual Studio를 찾지 못했습니다.' }
    # VsDevCmd.bat 안의 확장 스크립트가 vswhere.exe를 PATH에서 다시 찾으므로 설치 폴더를 PATH에 넣습니다.
    $env:Path = "$(Split-Path -Parent $vswhere);$env:Path"
    Import-Module (Join-Path $install 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $install -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
    Set-Location $script:RepoRoot
}

# 사용자가 데모나 EternalReturn을 하는 동안 창·GPU·소리 시험을 하지 않습니다. 조건은 엔진 VerifyEngine.ps1과 같습니다.
# 둘 중 하나가 떠 있으면 30초마다 다시 보며 끝날 때까지 기다리고, 5분마다 한 줄 적습니다.
function Wait-UserApps {
    $notice = [datetime]::MinValue
    while (Get-Process -ErrorAction SilentlyContinue | Where-Object { ($_.Path -like '*\Desktop\youmu-demo\*') -or ($_.ProcessName -like 'EternalReturn*') }) {
        if (((Get-Date) - $notice).TotalMinutes -ge 5) {
            # Write-Host: 부르는 스크립트의 결과 줄(파이프라인)에 섞이지 않습니다.
            Write-Host "[$(Get-Date -Format HH:mm:ss)] waiting: the demo or EternalReturn is running"
            $notice = Get-Date
        }
        Start-Sleep -Seconds 30
    }
}

if (-not $env:FMOD_ROOT) {
    $defaultFmod = 'C:\Program Files (x86)\FMOD SoundSystem\FMOD Studio API Windows'
    if (Test-Path -LiteralPath (Join-Path $defaultFmod 'api\core\inc\fmod.hpp')) { $env:FMOD_ROOT = $defaultFmod }
}

$wingetLinks = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Links'
if ((Test-Path -LiteralPath $wingetLinks) -and ($env:Path -notlike "*$wingetLinks*")) { $env:Path = "$wingetLinks;$env:Path" }

$script:EngineVerifyDir = Join-Path $script:RepoRoot 'Dependencies\PhantomCore\Scripts\Verify'
if (-not (Test-Path -LiteralPath (Join-Path $script:EngineVerifyDir 'VerifyLock.ps1'))) {
    throw "엔진 검증 도우미가 없습니다: $script:EngineVerifyDir. git submodule update --init --recursive로 서브모듈을 받으세요."
}
. (Join-Path $script:EngineVerifyDir 'VerifyLock.ps1')
