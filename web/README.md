# DragonFight in the browser

The earlier Three.js version of the game (r128 from cdnjs, GLTFLoader and SkeletonUtils
from jsDelivr). It plays the same rules as the PS5 version with the rigged Pip and
Thornback models, posed in code.

It loads `pip.json`, `thornback.json` (glTF JSON with embedded buffers) and their JPEG
textures (`pip_col/mr/nor.jpg`, `thornback_col/teal/gold/mr/nor.jpg`) from beside
`index.html`. Those are the owner's own art and are not in this repository, so the page
needs them added before it runs. The best score is kept in `localStorage`
(`dragonfight-hi`).
