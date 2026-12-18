// The schedule values the Frame fetches with every check (PRODUCT.md,
// "Schedule"). Fixed for now; a settings page may change them later.
// A slideshowEveryMinutes of 0 means the Slideshow is paused. The Frame refuses
// a reply with values it can't use; docs/api.md lists the limits.
export const SCHEDULE = {
  mains: { checkEveryMinutes: 15, slideshowEveryMinutes: 180 },
  battery: { checkEveryMinutes: 120, slideshowEveryMinutes: 0 },
  quietHours: { from: "22:00", to: "07:00" },
  // POSIX TZ string for the Grandparents' home, ready for the ESP32's configTzTime.
  timezone: "CET-1CEST,M3.5.0,M10.5.0/3",
};
