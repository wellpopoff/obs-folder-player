Folder Player для OBS Studio — портативная установка (Windows x64)
=================================================================

Этот архив ставит плагин в пользовательский каталог OBS — права
администратора не нужны.

Установка
---------
1. Распакуйте архив в любую папку.
2. Откройте PowerShell в этой папке и выполните:

       powershell -ExecutionPolicy Bypass -File .\install.ps1

   Плагин будет установлен в актуальной раскладке плагинов OBS 33+
   (DLL лежит прямо в папке плагина, данные — в data):

       %APPDATA%\obs-studio\plugins\folder-player\folder-player.dll
       %APPDATA%\obs-studio\plugins\folder-player\data\...
       %APPDATA%\obs-studio\scripts\auto_scene_switcher.lua

   Скрипт также выставит пользовательскую переменную окружения
   OBS_PLUGINS_PATH=%APPDATA%\obs-studio\plugins — без неё OBS не
   сканирует пользовательский каталог плагинов.

3. Перезапустите OBS Studio.

Дополнительно:
  * не устанавливать .lua-скрипт:  ... -NoScripts
  * другой корень плагинов:         ... -PluginsRoot "D:\obs-plugins"

Удаление
--------
    powershell -ExecutionPolicy Bypass -File .\install.ps1 -Uninstall

После установки
---------------
  * источник: Sources -> + -> Folder Player
  * панель:   Docks -> Folder Player (там же переключатель сцен день/ночь)
  * скрипт:   Tools -> Scripts -> + -> auto_scene_switcher.lua
              (не включайте его одновременно с переключателем в доке)

Требования: OBS Studio 33 или новее, Windows x64.

Примечание: этот портативный архив не заменяет обычный установщик
FolderPlayer-Setup.exe. Установщик ставит плагин для всех пользователей в
официальный каталог C:\ProgramData\obs-studio\plugins\folder-player и
требует прав администратора.

Сборка установщика на Windows:

    powershell -ExecutionPolicy Bypass -File .\build.ps1 -Installer
