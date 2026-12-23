# Digital Foto

A colour e-ink picture frame for the grandparents, fed with photos by a small group of family members. The grandparents only look and press buttons; everything else happens automatically.

## People

**Grandparents**:
The viewers of the Frame. They never configure, upload or manage anything.
_Avoid_: User, owner

**Family Member**:
One of the few people (about five) who send Photos to a Frame, or to several. Identified only by the name they give, not by an account. Which Frames they reach depends on the family passwords their phone knows.
_Avoid_: Uploader, user, sender, contributor

## Things

**Frame**:
The physical device in a grandparents' home: the e-ink display, its board, and its buttons. There can be several, one for each side of the family. Each has a name ("Oma & Opa Nord") and its own Photos, Trash, Settings, Frame Status and family password; nothing of one reaches another.
_Avoid_: Display, device, screen, ESP

**Photo**:
One picture sent by a Family Member, together with the Family Member's name and an optional Caption.
_Avoid_: Image, picture, upload, file

**Caption**:
An optional short text a Family Member attaches to a Photo, shown on the Frame together with their name.
_Avoid_: Description, message, title

**Upload Page**:
The web page, saved to the home screen, where Family Members send Photos. Each Frame has its own family password, shared by its Family Members; a phone can know several.
_Avoid_: App, portal, website

## Behaviour

**Slideshow**:
The Frame's normal behaviour of moving through all Photos on a schedule.
_Avoid_: Rotation, playlist, carousel

**New Photo**:
A Photo the Frame has not yet shown. New Photos take priority over the Slideshow and appear as soon as possible.
_Avoid_: Fresh photo, latest, unread

**New Photo Queue**:
The New Photos waiting to be shown, oldest first. The Frame shows arrivals by itself; Next empties the queue before the Slideshow continues.

**Next**:
The button action that shows the oldest New Photo if any are waiting, otherwise the next Photo of the Slideshow.
_Avoid_: Forward, skip

**Back**:
The button action that steps back through the Photos the Frame actually showed, in order, like a browser's back button.
_Avoid_: Previous

**Orientation**:
Whether the Frame currently stands in landscape or portrait. Changed by a button press, never detected; the Frame remembers it.
_Avoid_: Rotation, mode

**Crop**:
The part of a Photo kept for one Orientation. Every Photo has one landscape Crop and one portrait Crop.
_Avoid_: Cutout, framing

**Frame Status**:
What the Frame last reported about itself: when it last checked in, whether it runs on mains or battery, and which Photo it shows.
_Avoid_: Health, heartbeat, telemetry

**Silence Alert**:
The email to a Frame's own family when the Frame has stopped checking in, and the second one once it is back.
_Avoid_: Notification, alarm, offline warning

**Setup Mode**:
The state in which the Frame opens its own hotspot so a Family Member can give it new Wi-Fi details. Starts by holding the Orientation button, or by itself after about an hour without Wi-Fi. Ends when new details work, when the button is held again, when the old Wi-Fi comes back (if it started by itself), or after half an hour (if somebody started it). Meanwhile the Slideshow carries on from the Local Stock and the buttons work.
_Avoid_: Config mode, pairing, AP mode

**Local Stock**:
The ready-to-show Photos the Frame keeps on itself so the Slideshow, Next and Back keep working without internet.
_Avoid_: Cache, buffer, offline storage

**Caption Strip**:
The white band along the bottom of the shown Photo with the Family Member's name and the Caption, also used for short notices such as lost Wi-Fi.
_Avoid_: Footer, overlay, banner

## On the Upload Page

**All Photos**:
The Upload Page's screen listing every Photo, where any Family Member can delete one.
_Avoid_: Gallery, album, library

**Trash**:
Where deleted Photos are kept for 30 days and can be restored. The page calls it "Zuletzt gelöscht".
_Avoid_: Bin, archive, deleted items

**Settings**:
The Upload Page's screen for how often the Frame checks and changes its Photo, and when it rests.
_Avoid_: Preferences, options, configuration

**Quiet Hours**:
The daily span in which the Frame neither checks nor changes its Photo by itself. Its buttons still work.
_Avoid_: Night mode, sleep, do not disturb

### German words on the page

The Upload Page is German and says "du". It uses one word for each thing:

| Term | On the page |
|---|---|
| Frame | Rahmen (der Rahmen) |
| another Frame, added to a phone | weiterer Rahmen |
| Photo | Foto |
| New Photo | neues Foto |
| Caption | Bildtext |
| All Photos | Alle Fotos |
| Trash | Zuletzt gelöscht (as in the iPhone's Fotos app) |
| Settings | Einstellungen |
| Slideshow | Diashow |
| paused (the Slideshow) | angehalten |
| Quiet Hours | Ruhezeit |
| landscape / portrait | Querformat / Hochformat |
| family password | Familienpasswort |
| a Frame whose password the phone no longer has | Passwort fehlt |
| the Frame's check | Abruf / abrufen |
| the Frame's check-in (Frame Status line) | sich melden ("hat sich vor 12 Min. gemeldet") |
| Centre (editor button) | Mitte |
| Send all (send) | Alle senden (senden) |
| the crop box in the editor | Feld (never "Rahmen") |
| the Frame's buttons | Tasten |
| mains / battery | am Stromnetz / mit Akku |
