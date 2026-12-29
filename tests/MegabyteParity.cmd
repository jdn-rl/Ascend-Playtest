@echo off
rem Run from build\megabyte in a VS x64 Developer Command Prompt; upstream is the pinned ByteBotpack checkout.
setlocal
set "INCREF=upstream\inc"
set "GYM=%INCREF%\RLGymCPP"
set "SIM=%INCREF%\RocketSim\src"
cl /nologo /std:c++20 /EHsc /O2 /Gy /D_USE_MATH_DEFINES /I"%INCREF%" /I"%INCREF%\RocketSim\libsrc\bullet3-3.24" ..\..\AscendTraining\tests\MegabyteParity.cpp "%GYM%\ObsBuilders\ByteObs.cpp" "%GYM%\ObsBuilders\AdvancedObs.cpp" "%GYM%\GameStates\StateUtil.cpp" "%GYM%\ActionParsers\ByteAction.cpp" "%SIM%\Math\Math.cpp" "%SIM%\Math\MathTypes\MathTypes.cpp" /link /OPT:REF /OUT:MegabyteParity.exe
if errorlevel 1 exit /b 1
.\MegabyteParity.exe

