/*
 * Host harness for the v141 mediaserverd injection patch.
 *
 * It compiles the exact generated block (ms_block.inc) and the exact call site
 * (callsite.inc) that the kernel diff adds, with a small stand-in for
 * PE_parse_boot_argn and struct image_params.  The argv area is filled the way
 * exec_extract_strings() fills it, so ip_strendp, ip_strspace, ip_argspace and
 * ip_envc are live when the injectors run.
 *
 * Usage: harness <target> <y35a_ms> <y35a_bb> [env ...]
 * Prints the resulting environment, one entry per line.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define ENV_BUF 8192

struct image_params {
	char ip_strings[512];
	char ip_env_area[ENV_BUF];
	char *ip_strendp;
	int ip_strspace;
	int ip_argspace;
	int ip_envc;
};

static int g_ms_mode;
static int g_bb_mode;

static int
PE_parse_boot_argn(const char *name, void *out, int size)
{
	int v;

	if (strcmp(name, "y35a_ms") == 0) {
		v = g_ms_mode;
	} else if (strcmp(name, "y35a_bb") == 0) {
		v = g_bb_mode;
	} else {
		return 0;
	}
	if (size <= 0) {
		return 0;
	}
	if (size > (int)sizeof(int)) {
		size = (int)sizeof(int);
	}
	memcpy(out, &v, (size_t)size);
	return 1;
}

#include "ms_block.inc"

static int
harness_exec_extract(struct image_params *imgp, int new_ptr_size)
{
	int error;

	/* The backboardd injector runs first, exactly as in the kernel. */
	error = y35a_bb_inject_env(imgp, y35a_bb_mode_get(), new_ptr_size);
	if (error) {
		return error;
	}

#include "callsite.inc"

	return 0;
}

static void
env_fill(struct image_params *imgp, const char *target, int nenv, char **envv,
    int new_ptr_size)
{
	char *p = imgp->ip_env_area;
	int i;

	imgp->ip_strendp = p;
	imgp->ip_strspace = ENV_BUF;
	imgp->ip_argspace = ENV_BUF;
	imgp->ip_envc = 0;
	snprintf(imgp->ip_strings, sizeof(imgp->ip_strings), "executable_path=%s", target);
	for (i = 0; i < nenv; i++) {
		size_t slen = strlen(envv[i]) + 1;
		memcpy(p, envv[i], slen);
		p += slen;
		imgp->ip_strspace -= (int)slen;
		imgp->ip_argspace -= (int)(slen + (size_t)new_ptr_size);
		imgp->ip_envc++;
	}
	imgp->ip_strendp = p;
}

int
main(int argc, char **argv)
{
	struct image_params imgp;
	const int new_ptr_size = 8;
	char *envv[16];
	int nenv = 0;
	int error;
	const char *p;
	int i;

	if (argc < 4) {
		fprintf(stderr, "usage: %s <target> <y35a_ms> <y35a_bb> [env ...]\n", argv[0]);
		return 2;
	}
	g_ms_mode = atoi(argv[2]);
	g_bb_mode = atoi(argv[3]);
	for (i = 4; i < argc && nenv < 16; i++) {
		envv[nenv++] = argv[i];
	}

	memset(&imgp, 0, sizeof(imgp));
	env_fill(&imgp, argv[1], nenv, envv, new_ptr_size);
	error = harness_exec_extract(&imgp, new_ptr_size);
	if (error) {
		printf("ERROR=%d\n", error);
		return 1;
	}

	p = imgp.ip_env_area;
	i = 0;
	while (i < imgp.ip_envc && p < imgp.ip_strendp) {
		size_t len = strlen(p);
		printf("%s\n", p);
		p += len + 1;
		i++;
	}
	return 0;
}
