#!/bin/bash

SCRIPTSRC=`readlink -f "$0" || echo "$0"`
RUN_PATH=`dirname "${SCRIPTSRC}" || echo .`

install_prefix="$(realpath -- "${RUN_PATH}/..")"

function install_desktop_entry()
{
    local installation_prefix="$1"
    local desktop_entries_dir="$2"

    local desktop_entry="\
[Desktop Entry]\n\
Name=Backdraft Viewer\n\
GenericName=Backdraft Viewer\n\
Comment=Client for accessing 3D virtual worlds\n\
Path=${installation_prefix}\n\
Exec=${installation_prefix}/backdraft\n\
Icon=${installation_prefix}/firestorm_icon.png\n\
Terminal=false\n\
Type=Application\n\
Categories=Game;Simulation;\n\
StartupNotify=true\n\
StartupWMClass="app.backdraftviewer.backdraft"\n\
X-Desktop-File-Install-Version=3.0"

    echo " - Installing menu entries in ${desktop_entries_dir}"
    WORK_DIR=`mktemp -d`
    echo -e $desktop_entry > "${WORK_DIR}/backdraft-viewer.desktop" || "Failed to install application menu!"
    desktop-file-install --dir="${desktop_entries_dir}" ${WORK_DIR}/backdraft-viewer.desktop
    rm -r $WORK_DIR

    update-desktop-database "${desktop_entries_dir}"
}

if [ "$UID" == "0" ]; then
    # system-wide
    install_desktop_entry "$install_prefix" /usr/local/share/applications
else
    # user-specific
    install_desktop_entry "$install_prefix" "$HOME/.local/share/applications"
fi
