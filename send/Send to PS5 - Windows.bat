@echo off
title Send FruitBasket + Puffco to PS5
if not exist "%~dp0send-to-ps5.ps1" (
  echo Unzip the whole download first: right-click the zip, Extract All, then run this again.
  pause
  exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0send-to-ps5.ps1"
