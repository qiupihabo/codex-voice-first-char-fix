$ErrorActionPreference='Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
 $compiler=(Get-Command 'g++.exe' -ErrorAction Stop).Source
 $flags=@('-std=c++17','-Os','-static','-fno-exceptions','-fno-rtti','-Wall','-Wextra','-Werror','-ffunction-sections','-fdata-sections','-finput-charset=UTF-8','-Wl,--gc-sections','-Wl,--no-insert-timestamp','-s','-municode')
 $libs=@('-lole32','-loleaut32','-luuid','-luser32','-lshell32')
 & $compiler @flags -DCHECK_ONLY -Wno-unused-function .\CodexVoiceSpace.cpp -o .\Checks.exe @libs
 if($LASTEXITCODE -ne 0){throw 'Checks build failed'}
 & .\Checks.exe
 if ($LASTEXITCODE -ne 0){throw 'Tests failed'}
 & $compiler @flags -mwindows .\CodexVoiceSpace.cpp -o .\CodexVoiceSpace.exe @libs
 if ($LASTEXITCODE -ne 0){throw 'Program build failed'}
 Get-FileHash -Algorithm SHA256 -LiteralPath .\CodexVoiceSpace.exe | Select-Object -ExpandProperty Hash
} finally {Pop-Location}
