# Cloudflare as the backend

The Upload Page, Photo storage and the small API between Frame and Upload Page run on Cloudflare (a Worker and R2) rather than a home server or VPS. It is free at this scale, there is no machine to keep alive, and the Frame does not depend on anyone's home internet. The schedule settings live on the server so they can change without reflashing the Frame.

One Worker serves both the API and the Upload Page (as Workers static assets) instead of a separate Pages project: the page and the API share an origin, so there is no CORS and only one deploy. Cloudflare also points new projects to Workers static assets rather than Pages.
