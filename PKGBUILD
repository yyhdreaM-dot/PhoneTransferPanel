# Maintainer: dartist <3417992175@qq.com>
pkgname=phonetransferpanel
pkgver=1.0.0
pkgrel=1
pkgdesc="LAN file receiver with QR code, phone uploads, tray operation and an Omarchy bar widget"
arch=('x86_64' 'aarch64')
url="https://github.com/yyhdreaM-dot/PhoneTransferPanel"
license=('MIT' 'Apache-2.0')
depends=('qt6-base' 'hicolor-icon-theme')
makedepends=('cmake')
source=("git+https://github.com/yyhdreaM-dot/PhoneTransferPanel.git#tag=v$pkgver")
sha256sums=('SKIP')

build() {
  cmake \
    -S "$srcdir/PhoneTransferPanel" \
    -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr
  cmake --build build
}

package() {
  DESTDIR="$pkgdir" cmake --install build
}
