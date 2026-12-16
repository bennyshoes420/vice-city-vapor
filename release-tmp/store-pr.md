Title: Add Vice City Vapor (puffco)

Line to add to mirrors.json (inside the list, with a comma after the entry before it):

  {"slug": "puffco", "github": "bennyshoes420/vice-city-vapor", "install": "install-vice-city-vapor.elf", "author": "bennyshoes420"}

PR description:

Adds Vice City Vapor (slug `puffco`): control a Puffco Peak Pro from the GTA VI phone over the PS5's own Bluetooth.

- Source: https://github.com/bennyshoes420/vice-city-vapor (GPL-3.0, built on the FruitBasket SDK)
- Installer: `install-vice-city-vapor.elf` on the repo's latest release (1.0.3), built with `make release` against FruitBasket 0.3.1
- Tested on a PS5 under FruitBasket 0.3.1 with its own host (no bundled phoned)
