#ifndef JAVA_PREFS_H
#define JAVA_PREFS_H
void prefs_load(void);
const char *prefs_get(const char *key);      /* NULL if missing */
void prefs_set(const char *key, const char *value);
void prefs_delete(const char *key);
void prefs_flush(void);                      /* writes to disk if changed */
const char *prefs_language(void);
#endif
