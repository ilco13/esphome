#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "esp_http_server.h"

/* Admin password (PBKDF2-SHA256 in NVS) and cookie sessions. */
esp_err_t auth_init(void);
typedef enum { AUTH_OK, AUTH_BAD, AUTH_LOCKED } auth_result_t;
/* On success fills token (65 chars) */
auth_result_t auth_login(const char *password, char *token, int *retry_after_s);
void auth_logout(const char *token);
bool auth_check_token(const char *token);      /* also refreshes the 30 min timeout */
bool auth_default_password(void);              /* still the factory password: the UI shows a reminder */
/* Closes every session except keep_token (may be NULL). */
esp_err_t auth_set_password(const char *new_password, const char *keep_token);
bool auth_verify_password(const char *password);

/* Extracts the "sid" cookie; returns true if the request carries a valid session. */
bool auth_request_ok(httpd_req_t *req);
/* Same cookie, copied to token (at least 80 bytes); false if absent. */
bool auth_request_token(httpd_req_t *req, char *token, size_t size);
