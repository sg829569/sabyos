// Generated from the former Python sabyOS Store (Hotfix 66: C++/Qt5 port).
// Catalog, extension list, descriptions, navigation and theme palettes.
#pragma once
#include <QString>
#include <QStringList>
#include <QList>

struct StoreEntryDef { const char *id; const char *kind; const char *name; const char *cat; const char *icon; const char *size; const char *desc; const char *source; bool featured; const char *button; };

static const StoreEntryDef STORE_CATALOG[] = {
    {"vlc", "apt", "VLC media player", "Apps", "vlc", "70 MB", "Play almost every video, music and stream format.", "", true, ""},
    {"gimp", "apt", "GIMP", "Creativity", "gimp", "130 MB", "Edit photos and create images with a free Photoshop alternative.", "", true, ""},
    {"steam", "steam", "Steam", "Games", "steam", "Valve launcher + games", "Game store and launcher for Windows and Linux games. Installs from Valve's official Steam repository, not Flatpak.", "Valve Steam website", true, ""},
    {"obs-studio", "apt", "OBS Studio", "Creativity", "obs-studio", "120 MB", "Record your screen and stream to Twitch or YouTube.", "", true, ""},
    {"com.discordapp.Discord", "flatpak", "Discord", "Apps", "discord", "~100 MB", "Chat and voice calls with friends and communities (Flathub).", "", true, ""},
    {"com.spotify.Client", "flatpak", "Spotify", "Apps", "spotify", "~200 MB", "Play music and podcasts (Flathub). Needs a Spotify account.", "", true, ""},
    {"krita", "apt", "Krita", "Creativity", "krita", "250 MB", "Draw and paint digital art with a KDE painting studio.", "", true, ""},
    {"p7zip-full", "apt", "7-Zip", "System", "package-x-generic", "10 MB", "Open and create 7z, zip, rar and many other archives.", "", true, ""},
    {"lxde-core", "lxde", "LXDE (Low-end gaming desktop)", "System", "computer", "About 40 MB", "Very light desktop for low-end gaming on 8 GB, 4 GB or less RAM, tuned to use less RAM. Adds lxpanel, Openbox, PCManFM, LXTerminal, LXRandR, logout and Super+L lock to the lock screen. Needs Internet.", "Debian 12 repository", true, ""},
    {"wine12", "wine12", "Wine 12 (unstable, 32/64-bit)", "System", "wine", "100 MB download / 650 MB disk", "Combined 32-bit and 64-bit Wine 12 (new WoW64) for newer Windows apps and games. Needs Internet and an installed sabyOS disk. Wine 11 stays installed as a fallback.", "Wine 12.0-rc2 community build", true, ""},
    {"winetricks", "winetricks", "Winetricks", "Games", "applications-games", "Small (about 5 MB)", "Install Windows libraries, fonts and components in Wine from one helper. Uses the sabyOS Wine setup and does not install Debian Wine 8. Needs Internet for downloads.", "Winetricks + Debian helper tools", true, ""},
    {"playonlinux", "apt", "PlayOnLinux", "Games", "playonlinux", "About 120 MB", "Graphical front end for managing Wine versions and Windows apps. Uses the Wine already installed by sabyOS instead of downloading Debian Wine 8.", "Debian 12 (contrib)", true, ""},
    {"thunderbird", "apt", "Thunderbird", "Apps", "thunderbird", "180 MB", "Email, calendar and contacts from Mozilla.", "", false, ""},
    {"qbittorrent", "apt", "qBittorrent", "Apps", "qbittorrent", "30 MB", "Download torrents with a clean, open-source client.", "", false, ""},
    {"transmission-gtk", "apt", "Transmission", "Apps", "transmission", "20 MB", "A light and simple BitTorrent downloader.", "", false, ""},
    {"remmina", "apt", "Remmina", "Apps", "remmina", "40 MB", "Connect to remote desktops with RDP, VNC and SSH.", "", false, ""},
    {"filezilla", "apt", "FileZilla", "Apps", "filezilla", "25 MB", "Transfer files with FTP, FTPS and SFTP.", "", false, ""},
    {"org.telegram.desktop", "flatpak", "Telegram Desktop", "Apps", "telegram", "~120 MB", "Fast cloud messaging and calls (Flathub).", "", false, ""},
    {"com.usebottles.bottles", "flatpak", "Bottles", "Apps", "bottles", "~400 MB", "Run Windows apps and games with Wine in easy bottles (Flathub).", "", false, ""},
    {"supertuxkart", "apt", "SuperTuxKart", "Games", "supertuxkart", "500 MB", "Free kart racing game with many characters and tracks.", "", false, ""},
    {"0ad", "apt", "0 A.D.", "Games", "0ad", "1.2 GB", "Free real-time strategy game set in ancient times.", "", false, ""},
    {"xonotic", "apt", "Xonotic", "Games", "xonotic", "900 MB", "Fast arena first-person shooter.", "", false, ""},
    {"wesnoth", "apt", "The Battle for Wesnoth", "Games", "wesnoth", "400 MB", "Turn-based fantasy strategy game.", "", false, ""},
    {"minetest", "apt", "Minetest", "Games", "minetest", "60 MB", "Open-source block building and survival game.", "", false, ""},
    {"inkscape", "apt", "Inkscape", "Creativity", "inkscape", "180 MB", "Draw and edit vector graphics and SVG files.", "", false, ""},
    {"blender", "apt", "Blender", "Creativity", "blender", "250 MB", "3D modeling, animation and rendering.", "", false, ""},
    {"audacity", "apt", "Audacity", "Creativity", "audacity", "70 MB", "Record and edit audio and podcasts.", "", false, ""},
    {"kdenlive", "apt", "Kdenlive", "Creativity", "kdenlive", "220 MB", "Edit videos with a powerful multi-track editor.", "", false, ""},
    {"handbrake", "apt", "HandBrake", "Creativity", "handbrake", "60 MB", "Convert videos for phones, tablets and the web.", "", false, ""},
    {"darktable", "apt", "darktable", "Creativity", "darktable", "150 MB", "Organize and develop camera raw photos.", "", false, ""},
    {"git", "apt", "Git", "Developer", "git", "25 MB", "Version control for source code and projects.", "", false, ""},
    {"python3-pip", "apt", "Python pip", "Developer", "python3", "10 MB", "Install Python packages from PyPI.", "", false, ""},
    {"build-essential", "apt", "C/C++ build tools", "Developer", "applications-development", "150 MB", "GCC, make and headers for compiling software.", "", false, ""},
    {"wireshark", "apt", "Wireshark", "Developer", "wireshark", "220 MB", "Inspect network traffic and debug protocols.", "", false, ""},
    {"neovim", "apt", "Neovim", "Developer", "nvim", "30 MB", "Modern terminal text editor.", "", false, ""},
    {"vim", "apt", "Vim", "Developer", "vim", "30 MB", "Classic powerful terminal text editor.", "", false, ""},
    {"gparted", "apt", "GParted", "System", "gparted", "20 MB", "Create, resize and repair disk partitions.", "", false, ""},
    {"htop", "apt", "htop", "System", "utilities-terminal", "2 MB", "Interactive process and memory viewer for the terminal.", "", false, ""},
    {"neofetch", "apt", "Neofetch", "System", "utilities-terminal", "1 MB", "Show sabyOS system information in the terminal.", "", false, ""},
    {"timeshift", "apt", "Timeshift", "System", "timeshift", "40 MB", "Make system snapshots and restore the system after changes.", "", false, ""},
    {"keepassxc", "apt", "KeePassXC", "System", "keepassxc", "40 MB", "Store passwords safely in an offline database.", "", false, ""},
    {"com.github.tchx84.Flatseal", "flatpak", "Flatseal", "System", "flatseal", "~20 MB", "Manage permissions for Flatpak apps.", "", false, ""},
    {"gnome-software", "apt", "GNOME Software", "System", "org.gnome.Software", "25 MB", "GNOME app store with Flathub and Debian packages. A second store to use if Discover does not have an app.", "Debian 12 / GNOME app store", false, ""},
    {"synaptic", "apt", "Synaptic Package Manager", "System", "synaptic", "8 MB", "Fast GTK package manager for every Debian 12 package, with search and install queues.", "Debian 12 / package manager", false, ""},
    {"apper", "apt", "Apper Software Manager", "System", "org.kde.apper", "15 MB", "KDE package manager that uses PackageKit for updates and new apps.", "Debian 12 / KDE PackageKit store", false, ""},
    {"kde-wallet", "kwallet", "KDE Wallet", "System", "dialog-password", "About 5 MB", "KDE Wallet (KWallet) password wallet and KWalletManager. It is off by default on sabyOS; install it only when an app asks for KDE Wallet.", "Debian 12 / KDE Wallet Manager", false, ""},
};

static const StoreEntryDef STORE_EXTENSIONS[] = {
    {"desktop-plasma", "extension", "KDE Plasma desktop", "Extensions", "preferences-desktop", "About 350 MB", "Full KDE Plasma desktop (5.27) with the sabyOS theme. Install it if you chose the LXDE desktop only.", "sabyOS installer component", false, ""},
    {"lxde-core", "lxde", "LXDE desktop (Low-end gaming)", "Extensions", "preferences-desktop", "About 60 MB", "Very light desktop for low-end gaming and old PCs: lxpanel, Openbox, PCManFM, LXTerminal, LXRandR and logout.", "sabyOS installer component", false, ""},
    {"wine11", "extension", "Wine 11 + compatibility layer", "Extensions", "wine", "70 MB download / 650 MB disk", "Stable Wine 11 for Windows .exe and .msi apps, plus the sabyOS Compatibility Layer and Run 32-bit Windows App launcher. Needs Internet.", "sabyOS installer component", false, ""},
    {"wine12", "wine12", "Wine 12 (unstable, 32/64-bit)", "Extensions", "wine", "94 MB download / 650 MB disk", "Combined 32-bit and 64-bit Wine 12 (12.0-rc2) for newer Windows apps and games. Needs Internet and an installed disk.", "sabyOS installer component", false, ""},
    {"office", "extension", "LibreOffice office suite", "Extensions", "libreoffice-startcenter", "About 600 MB", "LibreOffice Writer, Calc and Impress for documents, sheets and slides. Needs Internet.", "sabyOS installer component", false, ""},
    {"gaming", "extension", "Steam and gaming tools", "Extensions", "steam", "About 1 GB", "Steam from Valve's official site, plus GameMode and MangoHud. Needs Internet.", "sabyOS installer component", false, ""},
    {"dev", "extension", "Developer tools", "Extensions", "applications-development", "About 350 MB", "Git, C/C++ build tools, Python pip and Python virtual environments. Needs Internet.", "sabyOS installer component", false, ""},
    {"media", "extension", "VLC media player", "Extensions", "vlc", "About 100 MB", "Play almost every video and music file. Needs Internet.", "sabyOS installer component", false, ""},
    {"winetricks", "winetricks", "Winetricks", "Extensions", "wine", "About 30 MB", "Install Windows libraries, fonts and components in Wine from one helper. Needs Internet.", "sabyOS installer helper", false, ""},
    {"sudo-password-on", "extension", "Ask for sudo password (recommended)", "Extensions", "dialog-password", "Setting", "Ask for your password for sudo, pkexec and admin apps. This is the safe default.", "sabyOS installer setting", false, ""},
    {"sudo-password-off", "extension", "Allow admin apps without a password", "Extensions", "dialog-password", "Setting", "Allow members of the sudo group to use sudo and admin apps without typing a password.", "sabyOS installer setting", false, ""},
    {"wine-versions", "wine-manager", "Wine version installer", "Extensions", "wine", "70-100 MB per version", "Select and install the Wine version you want: sabyWine 1.6.0, Wine 12.0-rc2, 11.23, 11.0 or 10.0. Each version needs Internet and about 650 MB disk space.", "sabyOS Wine manager", false, "Open"},
    {"winlayer", "winlayer", "Windows Compatibility Layer", "Extensions", "wine", "0.5-1.6 GB per engine", "All Windows engines in one layer: sabyWine (our modified Wine), .NET support (Wine Mono), GE-Proton, Proton (UMU-Proton) with umu-launcher, and LiberNT NT mode. sabyWine runs in the combined layer and as its own layer.", "sabyOS Windows layer", false, "Open"},
};

struct StoreDetailDef { const char *id; const char *text; };
static const StoreDetailDef STORE_DETAILS[] = {
    {"vlc", "VLC media player plays almost every video, music and stream file: MP4, MKV, AVI, MP3, FLAC, DVDs, webcams, network streams and online radio. It has subtitles, playlists, audio and video effects, and simple recording and streaming tools. It needs no extra codec packs."},
    {"gimp", "GIMP is a free image editor for photos, drawing, icons and artwork. It has layers, masks, selections, colour tools, filters, curves, text and many plugins. It opens Photoshop (PSD), PNG, JPEG, TIFF, WebP and many other files."},
    {"steam", "Steam is Valve's game store and launcher for Linux and Windows games. On sabyOS it installs from Valve's official Steam repository, adds the 32-bit graphics and sound libraries, and sets up Proton so many Windows-only games can run. You need a Steam account and an Internet connection. Your games are stored in your Steam library folder."},
    {"obs-studio", "OBS Studio records your screen, webcam and microphone and streams live to Twitch, YouTube and other services. It has scenes, sources, filters, transitions, an audio mixer and recording in common formats. Add extra features with plugins."},
    {"com.discordapp.Discord", "Discord is a chat app for text, voice and video calls in servers and direct messages. It has channels, threads, screen sharing, file sharing and game activity status. This version comes from Flathub and needs a Discord account."},
    {"com.spotify.Client", "Spotify plays music, podcasts and audiobooks from the Spotify catalogue. It has playlists, search, radio, lyrics and playback on your devices. This version comes from Flathub and needs a Spotify account and Internet."},
    {"krita", "Krita is a professional painting program for digital artists. It has many brushes, brush stabilizers, layers, vector tools, comic panel tools, animation support and colour management. It works with drawing tablets and opens PSD, PNG, TIFF and other formats."},
    {"p7zip-full", "7-Zip opens and creates 7z, ZIP, TAR, GZIP, BZIP2, XZ and many other archive formats. It also opens RAR, CAB, ISO and WIM files. The 7z format has strong compression and AES-256 encryption. It works from the file manager and from the terminal with 7z, 7za and 7zr."},
    {"lxde-core", "LXDE is a very light desktop for older PCs and for gaming on 8 GB, 4 GB or less RAM. It uses the Openbox window manager, lxpanel, PCManFM file manager, LXTerminal, LXRandR display settings and a logout menu. sabyOS tunes it to use less memory and adds Super+L lock."},
    {"wine12", "Wine 12 (unstable, 32/64-bit) runs newer Windows apps and games with the new WoW64 mode, so one combined runtime handles both 32-bit and 64-bit programs. sabyOS downloads a pinned Wine 12.0-rc2 build, checks its SHA-256 and installs it to /opt/wine-devel. Your Wine 11 install stays as a fallback. Needs Internet and an installed disk; about 650 MB of disk space."},
    {"winetricks", "Winetricks installs Windows libraries, fonts, Visual C++ runtimes, .NET and other components into a Wine prefix from one helper. sabyOS uses its own Wine setup, so Debian Wine 8 is not installed. It needs Internet to download the components."},
    {"playonlinux", "PlayOnLinux is a graphical front end for running Windows apps and games with Wine, with a separate prefix for each program. On sabyOS it uses the Wine that sabyOS already installed instead of downloading Debian Wine 8."},
    {"thunderbird", "Mozilla Thunderbird is an email, calendar and contacts app. It supports IMAP and POP mail, multiple accounts, filters, tabs, OpenPGP encryption, a calendar and a task list. It can import mail and settings from other mail programs."},
    {"qbittorrent", "qBittorrent downloads and shares torrent files and magnet links. It has a search box for torrent sites, RSS downloads, speed limits, bandwidth scheduling, IP filtering and a web interface. It has no ads or extra toolbars."},
    {"transmission-gtk", "Transmission is a small, simple BitTorrent client. It downloads and seeds torrent files and magnet links, has speed limits, a queue, notifications and a peaceful simple window. It is a good choice for slow or older computers."},
    {"remmina", "Remmina connects to remote computers with RDP, VNC, SPICE, SSH and other protocols. It supports many open connections in tabs, saved connection profiles, a full-screen mode, clipboard and file sharing over RDP, and remote printing."},
    {"filezilla", "FileZilla is an FTP, FTPS and SFTP client for moving files between your PC and a server. It has a two-pane view, a site manager, drag and drop, transfer queues, bookmarks, filename filters and resume for large files."},
    {"org.telegram.desktop", "Telegram Desktop is a fast cloud messaging app for chats, groups, channels, voice and video calls and file sharing. Messages sync between your phone and computer. This version comes from Flathub and works with your Telegram account."},
    {"com.usebottles.bottles", "Bottles makes it easy to run Windows apps and games with Wine. Each app lives in its own bottle (prefix) with its own settings, dependencies and DXVK or VKD3D version. It has ready-made runners and a simple graphical setup. This version comes from Flathub."},
    {"supertuxkart", "SuperTuxKart is a free 3D kart racing game with many characters, tracks and game modes. It has single-player cups, time trials, a story mode and online multiplayer, with split-screen play for friends on one PC."},
    {"0ad", "0 A.D. is a free real-time strategy game set in ancient times. Build a city, gather resources, train an army and fight with many civilisations, each with its own units, buildings and technology. It has single-player scenarios, skirmishes and online multiplayer."},
    {"xonotic", "Xonotic is a fast arena first-person shooter. It has many weapons, game modes such as deathmatch, capture the flag and domination, bots, and support for online servers and LAN play. It runs on older graphics cards too."},
    {"wesnoth", "The Battle for Wesnoth is a turn-based fantasy strategy game. Recruit units, level them up and fight on many campaigns and multiplayer maps. It is easy to learn and deep to master, and comes with a campaign editor and map editor."},
    {"minetest", "Minetest is an open-source sandbox game for building and surviving in block worlds. Dig, craft, build and explore alone or with friends on servers. Many mods, texture packs and game modes are free to download."},
    {"inkscape", "Inkscape is a vector graphics editor for logos, icons, diagrams, illustrations and print design. It has Bezier drawing tools, shapes, text, clones, layers, filters and extensions, and saves SVG files that scale to any size. It can also open PDF, EPS and AI files."},
    {"blender", "Blender is a full 3D creation suite for modelling, sculpting, animation, rigging, simulation, rendering, video editing and compositing. It has a fast renderer, a node editor for materials and a video sequencer. It is used for 3D art, games, animation and film."},
    {"audacity", "Audacity records and edits audio. Cut, copy, mix, add effects, remove noise, change speed or pitch, and export WAV, MP3, Ogg and FLAC files. It works with microphones, records computer playback and shows waveform and spectrum views."},
    {"kdenlive", "Kdenlive is a multi-track video editor for cutting and finishing videos. It has many tracks, effects, transitions, titles, colour correction, proxy editing for slow PCs and export to many formats. It is part of the KDE project."},
    {"handbrake", "HandBrake converts video for phones, tablets, TVs and the web. It has ready-made presets, cropping, filters, subtitles, chapters and support for MP4 and MKV output. It can convert a whole folder of videos in a queue."},
    {"darktable", "darktable is a photo editor and organiser for camera RAW files. It has a non-destructive workflow, many modules for colour, tone, sharpening and noise, tethered shooting, a map view and printing. Your original photo files stay untouched."},
    {"git", "Git is the version control system for source code and projects. It records changes, makes branches and merges work from many people. Use it in a terminal or with a graphical tool; it can also download projects from GitHub and other hosts."},
    {"python3-pip", "pip installs extra Python packages from PyPI. Use it to add libraries and tools for Python 3 programs. On Debian 12, pip may warn about system packages; sabyOS includes python3-venv so you can make a virtual environment for a project."},
    {"build-essential", "The C/C++ build tools install GCC, G++, make, the C library headers and dpkg-dev. You need them to compile programs from source, build kernel modules and install some Python or Node packages that contain native code."},
    {"wireshark", "Wireshark captures and inspects network traffic. It shows each packet in detail, decodes hundreds of protocols, has display filters, colour rules and statistics, and can read saved capture files. Start the Wireshark item in the menu to capture with administrator rights."},
    {"neovim", "Neovim is a modern text editor for the terminal based on Vim. It has modes, fast keyboard commands, syntax highlighting, plugins, a built-in terminal and language server support for programming. It works well over SSH and on low-end computers."},
    {"vim", "Vim is a classic text editor for the terminal. It has many modes, powerful commands and macros, syntax highlighting, split windows, spell checking and a huge set of plugins. It starts fast and works on any terminal."},
    {"gparted", "GParted is a graphical disk partition editor. Create, delete, resize, move, copy, check and label partitions, and format them as ext2/3/4, FAT32, NTFS, exFAT, Btrfs and more. It runs with administrator rights and shows the partition layout of each disk."},
    {"htop", "htop shows running processes, CPU, memory, swap and disk use in a colour terminal view. Sort and filter processes, change their priority, send signals and kill them with simple keys. It is a fast way to see what uses your computer."},
    {"neofetch", "neofetch shows a summary of your system in the terminal with the sabyOS logo: operating system, kernel, desktop, CPU, GPU, memory, disk and screen. It is a quick way to see your hardware and to share a system picture."},
    {"timeshift", "Timeshift makes snapshots of your system and lets you restore it after a bad update or change. Schedule automatic snapshots, keep a number of old copies, and restore a snapshot from the Timeshift window or from a live USB. Your personal files and home folder are kept."},
    {"keepassxc", "KeePassXC stores your passwords, notes and keys in an encrypted offline database. It has a strong password generator, browser integration, auto-type, one-time code support, SSH agent support and YubiKey support. The database file is protected by one master password."},
    {"com.github.tchx84.Flatseal", "Flatseal shows and changes the permissions of your Flatpak apps. Turn file system access, network, devices, environment variables and features on or off for each app, then reset to the defaults when needed. This version comes from Flathub."},
    {"gnome-software", "GNOME Software is a second app store for sabyOS. It shows Flathub apps and Debian packages, with updates, screenshots and categories. Use it when you want a different way to find or update an app."},
    {"synaptic", "Synaptic is a fast package manager for every Debian 12 package. Search, filter by section or status, mark packages for install, upgrade or remove, and apply them in one step. It shows package details, dependencies and files."},
    {"apper", "Apper is a KDE package manager that uses PackageKit. It lists updates and new apps from your configured Debian and Flatpak sources. It is a simple alternative when you want a KDE-style package window."},
    {"kde-wallet", "KDE Wallet (KWallet) stores passwords for apps that ask for it, in an encrypted wallet file with one master password. sabyOS turns the KDE Wallet service off by default: Wi-Fi passwords are saved with the network connection, and Plasma does not ask you to create a wallet. Install this item only if an app needs KDE Wallet. It installs KWalletManager and turns the wallet service on. Remove it again to turn the wallet off. Needs Internet."},
    {"desktop-plasma", "KDE Plasma is the full sabyOS desktop with the green Bloom theme: KWin compositor, Dolphin file manager, Konsole, System Settings, Plasma panels and widgets, notifications and the sabyOS apps. Install it if you chose LXDE only in the installer. It needs about 350 MB of disk space and Internet."},
    {"wine11", "Wine 11 + compatibility layer installs stable Wine 11 in /opt/wine-stable, the sabyOS Windows Compatibility Layer (sabyWine profile, Wine tools, DXVK and DirectX helpers) and the Run Windows App launchers. It runs .exe and .msi programs. Needs Internet and about 650 MB of disk space."},
    {"office", "LibreOffice is a free office suite. Writer makes documents and books, Calc makes spreadsheets and charts, and Impress makes presentations. It opens and saves Microsoft Office and OpenDocument files. Needs Internet and about 600 MB of disk space."},
    {"gaming", "Steam and gaming tools install Steam from Valve's official repository, plus GameMode (turns on CPU performance while a game runs) and MangoHud (shows FPS, temperatures and frame times in games). Needs Internet and about 1 GB of disk space."},
    {"dev", "Developer tools install Git, GCC and G++, make, Python pip and Python virtual environments. You can compile C and C++ programs, build kernel modules and work on Python and other projects. Needs Internet and about 350 MB of disk space."},
    {"media", "VLC media player plays almost every video, music and stream file with no extra codecs. It supports subtitles, playlists, network streams and simple recording. Needs Internet and about 100 MB of disk space."},
    {"sudo-password-on", "This setting makes sudo, pkexec and admin apps ask for your password. It is the safe default and is recommended for normal use. Turn it off only on a computer that nobody else can use."},
    {"sudo-password-off", "This setting lets members of the sudo group use sudo and admin apps without typing a password. It is faster, but any program running as your user can change the system. Keep the password on for shared or school computers."},
    {"wine-versions", "The Wine version installer downloads Wine builds from Kron4ek/Wine-Builds, checks their SHA-256 and installs them to /opt/wine-versions. Choose sabyWine 1.6.0, Wine 12.0-rc2, 11.23, 11.0 or 10.0 and switch the default Wine with one click. Each version needs Internet and about 650 MB of disk space."},
    {"winlayer", "The Windows Compatibility Layer holds all Windows engines in one place: sabyWine (our modified Wine), .NET support (Wine Mono), GE-Proton, Proton (UMU-Proton) with umu-launcher, and LiberNT NT mode in a QEMU virtual machine. Each download is checked with SHA-256. Open it to install, update or check each engine."},
};

struct StoreNavDef { const char *label; const char *icon; };
static const StoreNavDef STORE_NAV[] = {
    {"Featured", "starred"},
    {"Updates", "system-software-update"},
    {"Extensions", "preferences-desktop"},
    {"Customization", "preferences-desktop-theme"},
    {"Community", "system-users"},
    {"Debian 12 repo", "system-software-install"},
    {"Apps", "applications-internet"},
    {"Games", "applications-games"},
    {"Creativity", "applications-graphics"},
    {"Developer", "applications-development"},
    {"System", "applications-system"},
    {"Installed", "emblem-ok-symbolic"},
};

static const char *STORE_STYLE = R"SBYQSS(
* { font-family: "Ubuntu", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root { background: @bg; color: @text; }
QFrame#sidebar { background: @bg_log; border-right: 1px solid @border; }
QLabel#storeTitle { font-size: 16pt; font-weight: 600; color: @text_bright; }
QLabel#storeSub { color: @text_sub; font-size: 9pt; }
QListWidget#nav { background: transparent; border: none; outline: none; }
QListWidget#nav::item {
    color: @text_sub; padding: 10px 12px; margin: 2px 8px; border-radius: 4px;
}
QListWidget#nav::item:selected {
    background: @selection_bg; color: @selection_text; border-left: 3px solid @accent;
}
QListWidget#nav::item:hover:!selected { background: @bg_card_hover; }
QLabel#sideNote { color: @text_muted; font-size: 8.5pt; }
QLineEdit {
    background: @bg_field; color: @text; border: 1px solid @border_input;
    border-radius: 4px; padding: 9px 12px;
}
QLineEdit:focus { border-color: @accent; }
QPushButton {
    background-color: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 4px; padding: 7px 14px;
}
QPushButton:hover { background-color: @button_hover_bg; border-color: @accent; }
QPushButton:pressed { background-color: @selection_bg; }
QPushButton#primary {
    background-color: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background-color: @accent_hover; border-color: @accent_hover; }
QPushButton#installedBtn {
    background-color: @bg_card; color: @good; border: 1px solid @border;
}
QPushButton:disabled { color: @text_disabled; background-color: @bg_log; border-color: @border_disabled; }
QFrame#hero {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 @border_soft, stop:0.55 @bg_header2, stop:1 @accent);
    border: 1px solid @accent; border-radius: 6px;
}
QLabel#heroTitle { font-size: 22pt; font-weight: 600; color: @selection_text; }
QLabel#heroSub { font-size: 11pt; color: @text_card_title; }
QLabel#heroBadge {
    background: @bg; color: @good; border: 1px solid @accent;
    border-radius: 10px; padding: 4px 10px; font-size: 8.5pt; font-weight: 600;
}
QLabel#sectionTitle { font-size: 15pt; font-weight: 600; color: @text; }
QLabel#muted { color: @text_muted; }
QFrame#card {
    background: @bg_card; border: 1px solid @border; border-radius: 6px;
}
QFrame#card:hover { border-color: @accent; background: @bg_card_hover; }
QLabel#appName { font-size: 11pt; font-weight: 600; color: @text_bright; }
QLabel#appMeta { color: @text_muted; font-size: 8.5pt; }
QLabel#appDesc { color: @text_sub; font-size: 9pt; }
QScrollArea { border: none; background: transparent; }
QScrollBar:vertical { background: @bg; width: 10px; }
QScrollBar::handle:vertical { background: @border_soft; border-radius: 4px; min-height: 24px; }
QScrollBar::handle:vertical:hover { background: @accent; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; }
QStatusBar { background: @bg_log; color: @text_muted; }
QProgressDialog { background: @bg_card; color: @text; }
QLabel#appTitle { font-size: 11pt; font-weight: 600; color: @text_bright; }
)SBYQSS";

static const char *STORE_PRIMARY_QSS = R"SBYQSS(QPushButton { background-color: @accent; color: @accent_text; border: 1px solid @accent; border-radius: 4px; padding: 8px 18px; font-weight: 600; }QPushButton:hover { background-color: @accent_hover; border-color: @accent_hover; }QPushButton:pressed { background-color: @accent_pressed; }QPushButton:disabled { background-color: @button_hover_bg; color: @text_card_title; border-color: @accent; })SBYQSS";

static const char *STORE_DANGER_QSS = R"SBYQSS(QPushButton { background-color: @danger_bg; color: @danger_fg; border: 1px solid @danger_border; border-radius: 4px; padding: 8px 18px; }QPushButton:hover { background-color: @danger_bg_hover; color: @danger_fg_hover; border-color: @err_border; }QPushButton:disabled { background-color: @danger_bg_off; color: @danger_fg_off; border-color: @danger_border_off; })SBYQSS";

static const char *STORE_SECONDARY_QSS = R"SBYQSS(QPushButton { background-color: @button_bg; color: @text; border: 1px solid @border_soft; border-radius: 4px; padding: 8px 16px; }QPushButton:hover { background-color: @button_hover_bg; border-color: @accent; })SBYQSS";

struct StoreColorDef { const char *key; const char *value; };
static const StoreColorDef STORE_COLORS_GREEN[] = {
    {"bg", "#07110c"},
    {"bg_card", "#0c1a13"},
    {"bg_card_hover", "#0f2118"},
    {"bg_log", "#050d09"},
    {"bg_field", "#0e1e16"},
    {"bg_header1", "#0d2c1d"},
    {"bg_header2", "#145a38"},
    {"bg_header3", "#1f8f58"},
    {"border", "#1e4030"},
    {"border_soft", "#28513c"},
    {"border_input", "#2a4d3b"},
    {"border_disabled", "#173023"},
    {"accent", "#2be879"},
    {"accent_hover", "#54f294"},
    {"accent_text", "#04110b"},
    {"text", "#e8f6ee"},
    {"text_bright", "#f2fff8"},
    {"text_title", "#f2fff8"},
    {"text_card_title", "#d9ffe9"},
    {"text_sub", "#b9e6cf"},
    {"text_muted", "#94bfa8"},
    {"text_disabled", "#5d7c6b"},
    {"text_log", "#c8efd9"},
    {"good", "#7cf2ae"},
    {"warn", "#ffd27a"},
    {"err", "#ff8a97"},
    {"button_bg", "#10241a"},
    {"button_hover_bg", "#173b2a"},
    {"scroll", "#2a5942"},
    {"scroll_hover", "#2be879"},
    {"selection_bg", "#174a33"},
    {"selection_text", "#f4fff9"},
    {"sel_bg", "#174a33"},
    {"sel_text", "#f4fff9"},
    {"list_bg", "#0d1813"},
    {"status_ok", "#7cf2ae"},
    {"accent_soft", "#0f2119"},
    {"tab_bg", "#10241a"},
    {"item_selected", "#2e3d35"},
    {"accent_pressed", "#20b85f"},
    {"err_border", "#ff6b7a"},
    {"err_dark", "#e84855"},
    {"border_danger", "#6b3a3a"},
    {"danger_bg", "#3a1218"},
    {"danger_fg", "#ffb3bd"},
    {"danger_border", "#7a2634"},
    {"danger_bg_hover", "#561a24"},
    {"danger_fg_hover", "#ffd7dd"},
    {"danger_bg_off", "#1b1013"},
    {"danger_fg_off", "#8a5c64"},
    {"danger_border_off", "#3a2228"},
    {"item_selected_text", "#ffffff"},
    {"button_accent", "#1f6f4a"},
    {"graph_bg", "#1e1e1e"},
    {"graph_grid", "#303030"},
    {"dialog_bg", "#0c1a13"},
    {"toast_bg", "#07110c"},
};

static const StoreColorDef STORE_COLORS_PINK[] = {
    {"bg", "#2a0a1f"},
    {"bg_card", "#3a1028"},
    {"bg_card_hover", "#4a1634"},
    {"bg_log", "#200815"},
    {"bg_field", "#320d23"},
    {"bg_header1", "#47112f"},
    {"bg_header2", "#8f1f5c"},
    {"bg_header3", "#e23f8c"},
    {"border", "#6b2550"},
    {"border_soft", "#7e2f5f"},
    {"border_input", "#8a3568"},
    {"border_disabled", "#4a1a36"},
    {"accent", "#ff529e"},
    {"accent_hover", "#ff78b6"},
    {"accent_text", "#2a0a1f"},
    {"text", "#ffe0f2"},
    {"text_bright", "#fff0f8"},
    {"text_title", "#fff0f8"},
    {"text_card_title", "#ffd3ea"},
    {"text_sub", "#f5bbd8"},
    {"text_muted", "#d69bbb"},
    {"text_disabled", "#8f6480"},
    {"text_log", "#ffd6ea"},
    {"good", "#ff9ccb"},
    {"warn", "#ffd27a"},
    {"err", "#ff8a97"},
    {"button_bg", "#451433"},
    {"button_hover_bg", "#5a1b42"},
    {"scroll", "#7a2f5a"},
    {"scroll_hover", "#ff529e"},
    {"selection_bg", "#6b1b4a"},
    {"selection_text", "#fff0f8"},
    {"sel_bg", "#6b1b4a"},
    {"sel_text", "#fff0f8"},
    {"list_bg", "#320d23"},
    {"status_ok", "#ff9ccb"},
    {"accent_soft", "#4a1634"},
    {"tab_bg", "#451433"},
    {"item_selected", "#5a1b42"},
    {"accent_pressed", "#e23f8c"},
    {"err_border", "#ff5c7a"},
    {"err_dark", "#ff5c7a"},
    {"border_danger", "#7e2f5f"},
    {"danger_bg", "#5a1630"},
    {"danger_fg", "#ffc2cf"},
    {"danger_border", "#a8324f"},
    {"danger_bg_hover", "#7a2040"},
    {"danger_fg_hover", "#ffe0e8"},
    {"danger_bg_off", "#3a1526"},
    {"danger_fg_off", "#8f6480"},
    {"danger_border_off", "#5c2438"},
    {"item_selected_text", "#fff0f8"},
    {"button_accent", "#8f1f5c"},
    {"graph_bg", "#200815"},
    {"graph_grid", "#4a1a36"},
    {"dialog_bg", "#3a1028"},
    {"toast_bg", "#2a0a1f"},
};

