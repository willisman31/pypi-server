/*
 * check_headers.c - all public headers must compile together, both as C and
 * as C++ ("make check" builds this file both ways; it also compiles each
 * header on its own).
 */
#include "../src/ps_base.h"
#include "../src/ps_config.h"
#include "../src/ps_dist.h"
#include "../src/ps_escape.h"
#include "../src/ps_http.h"
#include "../src/ps_httpd.h"
#include "../src/ps_index.h"
#include "../src/ps_log.h"
#include "../src/ps_name.h"
#include "../src/ps_os.h"
#include "../src/ps_repo.h"
#include "../src/ps_sha256.h"
#include "../src/ps_str.h"
#include "../toml-parser/toml.h"

int main(void)
{
	return 0;
}
