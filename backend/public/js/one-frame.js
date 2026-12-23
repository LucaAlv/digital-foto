// Requests tied to one Frame. All Photos and Settings show one Frame at a time,
// and every Frame has a Photo 1, so nothing asked for one Frame may arrive after
// the screen has moved on to another.

/**
 * @param {string} password fixed here, and never read again later
 */
export function oneFrame(password) {
  let closed = false;
  return {
    password,
    /**
     * Hands back the answer, unless the Frame was closed meanwhile: then it never
     * settles, so nothing after the `await` runs. Whatever must happen in any case
     * (a control enabled again) therefore belongs where the next Frame is opened.
     * @template T @param {(password: string) => Promise<T>} request @returns {Promise<T>}
     */
    ask(request) {
      return new Promise((resolve, reject) => {
        if (closed) return;
        request(password).then(
          (answer) => closed || resolve(answer),
          (error) => closed || reject(error),
        );
      });
    },
    /** Another Frame is shown from here on. */
    close() {
      closed = true;
    },
  };
}
