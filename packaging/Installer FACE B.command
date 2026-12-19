#!/bin/bash
# Installe FACE B pour l'utilisateur courant (VST3 + AU).
cd "$(dirname "$0")" || exit 1
V="$HOME/Library/Audio/Plug-Ins/VST3"; C="$HOME/Library/Audio/Plug-Ins/Components"
mkdir -p "$V" "$C"
rm -rf "$V/FACE B.vst3" "$C/FACE B.component"
cp -R "FACE B.vst3" "$V/" && cp -R "FACE B.component" "$C/" || { echo "Echec de la copie."; read -r; exit 1; }
xattr -dr com.apple.quarantine "$V/FACE B.vst3" "$C/FACE B.component" 2>/dev/null
killall -9 AudioComponentRegistrar 2>/dev/null
echo; echo "FACE B est installe. Ouvre FL Studio puis Options > Manage plugins > Find installed plugins."
echo "Tu peux fermer cette fenetre."
