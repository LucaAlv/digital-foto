# Cloudflare as the backend

The Upload Page, Photo storage and the small API between Frame and Upload Page run on Cloudflare (Pages, R2, Workers) rather than a home server or VPS. It is free at this scale, there is no machine to keep alive, and the Frame does not depend on anyone's home internet. The schedule settings live on the server so they can change without reflashing the Frame.
