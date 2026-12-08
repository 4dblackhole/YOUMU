@echo off
rem Starts the QA build in watch mode for this run only: device removed data on, one line of statistics per second
rem in Data\Logs, and borrow checks that stop the run with a dump and a log line. Starting the normal EXE itself is
rem the normal mode. Option.ini is not changed.
start "" "%~dp0Y's Orchestral Unison - Melodic Ultimatum QA.exe" --diagnostics=watch
