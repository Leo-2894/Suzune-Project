@echo off
rem Issue #52 INP-02: the user checks that real mouse and keyboard use stops the input tool.
rem Run build.cmd first. The window stays open so the result can be read.
"%~dp0..\..\build\suzune_input.exe" user-check
cmd /k
