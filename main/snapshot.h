// /snapshot endpoint: serve the current display canvas as a PNG.
// Registered on the portal's httpd handle by ShuttleWebStart.
#pragma once

#include "esp_http_server.h"

void ShuttleSnapshotRegister(httpd_handle_t server);