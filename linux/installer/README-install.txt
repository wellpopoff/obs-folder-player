Folder Player для OBS Studio — установка на другой машине
===========================================================

В комплекте:
  * плагин Folder Player (источник + док-панель) для OBS Studio;
  * скрипт auto_scene_switcher.lua (опционально; переключение сцен день/ночь).

Поддерживаются Windows x64 и Linux x86_64. Версия плагина 1.0.0.


LINUX (рекомендуется)
---------------------
Возьмите файл FolderPlayer-Setup-linux-x86_64.run и выполните в терминале:

    sh FolderPlayer-Setup-linux-x86_64.run

Установщик не требует root и сам находит конфигурацию OBS:
  * обычная установка:  ~/.config/obs-studio
  * Flatpak:            ~/.var/app/com.obsproject.Studio/config/obs-studio

Полезные варианты:

    sh FolderPlayer-Setup-linux-x86_64.run --list
        показать найденные каталоги OBS

    sh FolderPlayer-Setup-linux-x86_64.run --target flatpak
        только для Flatpak-OBS

    sh FolderPlayer-Setup-linux-x86_64.run --target /путь/к/obs-studio
        свой каталог конфигурации (там, где лежат plugins/ и scripts/)

    sh FolderPlayer-Setup-linux-x86_64.run --uninstall
        удалить плагин (и скрипт; --keep-scripts оставит скрипт)

Альтернатива — архив folder-player-linux-x86_64.tar.gz:

    tar -xzf folder-player-linux-x86_64.tar.gz
    sh install.sh          # OBS_PLUGIN_DIR=... для нестандартного пути
    sh uninstall.sh        # удалить

После установки перезапустите OBS Studio.


WINDOWS
-------
1. Соберите пакеты на Windows-машине (они не входят в Linux-артефакты):

       powershell -ExecutionPolicy Bypass -File .\build.ps1 -Installer

   Результат:
     dist\FolderPlayer-Setup.exe            — обычный установщик (админ)
     dist\FolderPlayer-portable-win64.zip   — портативный вариант (без админа)

2. Установщик: запустите FolderPlayer-Setup.exe (нужны права администратора).
   Он сам находит папку OBS Studio.

   Портативный вариант: распакуйте ZIP и выполните
     powershell -ExecutionPolicy Bypass -File .\install.ps1
   Плагин встанет в пользовательский каталог OBS, root/админ не нужен.
   Удаление: .\install.ps1 -Uninstall

3. Или скопируйте вручную:

       folder-player.dll                  -> <OBS>\obs-plugins\64bit\
       data\obs-plugins\folder-player\*   -> <OBS>\data\obs-plugins\folder-player\
       auto_scene_switcher.lua            -> %APPDATA%\obs-studio\scripts\

   (Для ручной установки удобнее пользовательский каталог плагинов:
    %APPDATA%\obs-studio\plugins\folder-player\bin\64bit\folder-player.dll
    и ...\plugins\folder-player\data\ — root не нужен.)


ЧТО УСТАНАВЛИВАЕТСЯ
-------------------
Linux:
  <config>/obs-studio/plugins/folder-player/bin/64bit/folder-player.so
  <config>/obs-studio/plugins/folder-player/data/{locale,manifest.json}
  <config>/obs-studio/scripts/auto_scene_switcher.lua

Windows:
  <OBS>\obs-plugins\64bit\folder-player.dll
  <OBS>\data\obs-plugins\folder-player\...
  %APPDATA%\obs-studio\scripts\auto_scene_switcher.lua


ПОСЛЕ УСТАНОВКИ
---------------
1. Перезапустите OBS Studio.
2. Sources -> + -> Folder Player.
3. Панель управления: Docks (Панели) -> Folder Player.
   Там же — нативный переключатель сцен день/ночь.
4. Скрипт auto_scene_switcher.lua (необязательно):
   Tools -> Scripts -> + -> выбрать auto_scene_switcher.lua.

ВАЖНО: в Debian/Ubuntu пакет OBS Studio собран БЕЗ поддержки скриптов,
поэтому .lua там не запускается — используйте переключатель в док-панели.
В Windows-сборке OBS и в Flatpak скрипт работает.
Не включайте оба переключателя (док и .lua) одновременно.

Требования к Linux: OBS Studio с Qt 6 (есть в любой сборке OBS), x86_64.
Плагин собран против OBS 31.1.1 и загружается в OBS 31.1 и новее.
