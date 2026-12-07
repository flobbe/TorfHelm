# esptool-js

Flashing over USB from the web app (F-USB-2), kept locally because the app works offline and has no build step (NF-STIL-20).

- Package: [esptool-js](https://github.com/espressif/esptool-js) 0.7.1 by Espressif, Apache-2.0 (see `LICENSE`)
- `esptool.js` is `bundle.js` from the npm package, unchanged (self-contained ES module)
- npm integrity: `sha512-vw1isT5ROHgpRmMG3y6B81dceeZ7O1WhF1x05qFbAlH8N0N/pOQqODzJLA+36lCbOXCw06iA4CWctyrQQ7VeSA==`

To update: download the new `esptool-js-<version>.tgz` from the npm registry, check its integrity, copy `package/bundle.js` to `esptool.js` and `package/LICENSE` here, and adjust this file.
