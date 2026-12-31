@echo off
rem Adds Demucs, the free neural stem splitter, for Crate Seven. Needs about 3 GB of space.
echo Setting up studio stems for Crate Seven. This takes a few minutes.
set "PY="
for %%v in (3.12 3.11 3.10 3.13 3.9) do if not defined PY ( py -%%v -c "import sys" >nul 2>&1 && set "PY=py -%%v" )
if not defined PY (
  echo.
  echo Python 3.9 to 3.13 is needed. Install 3.12 from https://www.python.org/downloads/ and run this again.
  pause
  exit /b 1
)
set "ENVDIR=%USERPROFILE%\.crate-seven\demucs-env"
%PY% -m venv "%ENVDIR%" || goto fail
"%ENVDIR%\Scripts\python.exe" -m pip install --upgrade pip
"%ENVDIR%\Scripts\python.exe" -m pip install demucs "torch<2.9" "torchaudio<2.9" soundfile || goto fail
"%ENVDIR%\Scripts\demucs.exe" --help >nul || goto fail
rem Optional extras: without them everything still works, only slower.
"%ENVDIR%\Scripts\python.exe" -m pip install --no-deps "openvino<2026" || echo OpenVINO isn't available here. Carrying on without it.
"%ENVDIR%\Scripts\python.exe" "%~dp0fast_stems.py" || echo The fast splitter didn't download. Run this again to retry.
echo.
echo Done. Load a record in Crate Seven. The first one takes longer, because the model downloads once.
pause
exit /b 0
:fail
echo.
echo Setup didn't finish. Read the message above, then run this again.
pause
exit /b 1
