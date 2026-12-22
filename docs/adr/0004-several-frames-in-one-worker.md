# Several Frames in one Worker

One Frame goes to each side of the family, and perhaps more later. Each needs its own Photos, trash, Settings, Frame Status, family password and secret key, and nothing of one may reach the other. One Worker, one R2 bucket and one Upload Page serve them all.

**The token picks the Frame.** The Worker secret `FRAMES` lists every Frame with an id that never changes, a name for the page, a key and a family password. Each key and each password belongs to exactly one Frame, so the API paths stay as they are and the firmware doesn't change: a request reaches only the Frame its token belongs to. The Worker refuses a list in which two keys or passwords are the same, also a key and a password compared as they are sent, and then lets nobody in. A `503`, not a `401`, so no phone forgets a password that is still right.

**Storage is prefixed.** Everything of a Frame lives under `frames/<id>/`; only `firmware/` is shared. The storage code gets a bucket that adds the prefix and takes it off the keys it returns (`frameBucket` in `backend/src/frames.ts`), rather than a prefix passed to every function, so one place does it and a key someone adds later can't cross Frames. The daily clean-up runs for each Frame, and one that fails doesn't stop the others.

The alternative was a separate Worker for each family: hardly any code, but a Photo for both sides would have to be sent twice by hand, on two pages, and every deploy and firmware update repeated.
