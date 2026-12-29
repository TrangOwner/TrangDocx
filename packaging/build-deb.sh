#!/bin/sh
# Đóng gói .deb (nhắm Debian 13 amd64). Chạy từ thư mục gốc của dự án.
set -e
VER=0.9.3
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
P=$(mktemp -d)
chmod 755 "$P"
install -Dm755 build/trangdocx "$P/usr/bin/trangdocx"
strip "$P/usr/bin/trangdocx"
install -Dm644 packaging/trangdocx.desktop "$P/usr/share/applications/trangdocx.desktop"
install -Dm644 packaging/trangdocx.svg "$P/usr/share/icons/hicolor/scalable/apps/trangdocx.svg"
install -Dm644 icons/LICENSE.txt "$P/usr/share/doc/trangdocx/copyright"
{ printf '\nTrangDocx: Mozilla Public License 2.0\n\n'; cat LICENSE
  printf '\ngeom/presetShapeDefinitions.xml (ECMA-376, from Apache POI): Apache License 2.0\n\n'; cat geom/LICENSE-Apache-2.0.txt; } >> "$P/usr/share/doc/trangdocx/copyright"
mkdir -p "$P/DEBIAN"
cat > "$P/DEBIAN/control" <<CTL
Package: trangdocx
Replaces: trangvan
Conflicts: trangvan
Version: $VER
Architecture: amd64
Maintainer: TrangOwner <noreply@github.com>
Section: editors
Priority: optional
Installed-Size: $(du -sk "$P/usr" | cut -f1)
Depends: libc6 (>= 2.38), libstdc++6, zlib1g, libssl3t64 | libssl3, libqt6core6t64 | libqt6core6, libqt6gui6 | libqt6gui6t64, libqt6widgets6 | libqt6widgets6t64, libqt6xml6 | libqt6xml6t64, libqt6printsupport6 | libqt6printsupport6t64, libqt6svg6, libhunspell-1.7-0, libhyphen0, hyphen-en-us, hunspell-vi, hunspell-en-us, fonts-liberation, fonts-crosextra-carlito, qt6-image-formats-plugins
Recommends: ibus-unikey | fcitx5-unikey, qt6-translations-l10n, qt6-gtk-platformtheme, qt6-wayland, fonts-crosextra-caladea, mythes-en-us, espeak-ng
Suggests: libreoffice-writer
Description: TrangDocx - trinh soan thao van ban .docx gon nhe
 Ung dung C++/Qt 6 voi bo dan trang rieng, giao dien ribbon, tieng Anh va tieng Viet.
CTL
dpkg-deb --root-owner-group -Zxz --build "$P" "trangdocx_${VER}_amd64.deb"
rm -rf "$P"
