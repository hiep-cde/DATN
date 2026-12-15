#ifndef TB_JSON_H
#define TB_JSON_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static inline const char *TbJsonSkipWs(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

/* Scan JSON keys outside string literals so quoted text inside values cannot
 * masquerade as keys, then return the trimmed start of the matching value. */
static inline const char *TbJsonFindValue(const char *json, const char *key) {
    if (json == NULL || key == NULL || key[0] == '\0') return NULL;
    size_t key_len = strlen(key);
    const char *p = json;

    while (*p != '\0') {
        if (*p != '"') {
            p++;
            continue;
        }
        p++;
        const char *str_start = p;
        bool has_escape = false;
        while (*p != '\0' && *p != '"') {
            if (*p == '\\' && p[1] != '\0') {
                has_escape = true;
                p += 2;
            } else {
                p++;
            }
        }
        if (*p != '"') return NULL;
        size_t tok_len = (size_t)(p - str_start);
        p++;

        const char *after = TbJsonSkipWs(p);
        if (*after == ':' && !has_escape && tok_len == key_len &&
            memcmp(str_start, key, key_len) == 0) {
            return TbJsonSkipWs(after + 1);
        }
    }
    return NULL;
}

static inline bool TbJsonGetString(const char *json, const char *key, char *out, size_t cap) {
    if (out != NULL && cap > 0U) out[0] = '\0';
    const char *v = TbJsonFindValue(json, key);
    if (v == NULL || *v != '"' || out == NULL || cap == 0U) return false;
    v++;
    size_t i = 0U;
    while (v[i] != '\0' && v[i] != '"' && i < (cap - 1U)) {
        if (v[i] == '\\') {
            out[0] = '\0';
            return false;
        }
        out[i] = v[i];
        i++;
    }
    if (v[i] != '"') {
        out[0] = '\0';
        return false;
    }
    const char *after = TbJsonSkipWs(&v[i + 1U]);
    if (*after != ',' && *after != '}' && *after != ']') {
        out[0] = '\0';
        return false;
    }
    out[i] = '\0';
    return true;
}

static inline bool TbJsonGetUint32(const char *json, const char *key, uint32_t *out) {
    const char *v = TbJsonFindValue(json, key);
    if (v == NULL || out == NULL) return false;
    uint32_t value = 0U;
    if (strncmp(v, "true", 4) == 0) {
        value = 1U;
        v += 4;
    } else if (strncmp(v, "false", 5) == 0) {
        v += 5;
    } else {
        bool quoted = (*v == '"');
        if (quoted) v++;
        if (*v < '0' || *v > '9') return false;
        do {
            uint32_t digit = (uint32_t)(*v++ - '0');
            if (value > (UINT32_MAX - digit) / 10U) return false;
            value = value * 10U + digit;
        } while (*v >= '0' && *v <= '9');
        if (quoted && *v++ != '"') return false;
    }
    v = TbJsonSkipWs(v);
    if (*v != ',' && *v != '}' && *v != ']') return false;
    *out = value;
    return true;
}

static inline bool TbJsonGetFloat(const char *json, const char *key, float *out) {
    const char *v = TbJsonFindValue(json, key);
    if (v == NULL || out == NULL) return false;
    if ((*v < '0' || *v > '9') && *v != '-' && *v != '.') return false;
    char *endp = NULL;
    float val = strtof(v, &endp);
    if (endp == v || !isfinite(val)) return false;
    const char *after = TbJsonSkipWs(endp);
    if (*after != ',' && *after != '}' && *after != ']') return false;
    *out = val;
    return true;
}

#endif /* TB_JSON_H */
