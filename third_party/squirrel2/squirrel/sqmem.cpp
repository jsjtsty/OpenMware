/*
	see copyright notice in squirrel.h
*/
#include "sqpcheader.h"
void *sq_vm_malloc(size_t size){	return malloc(size); }

void *sq_vm_realloc(void *p, size_t oldsize, size_t size){ return realloc(p, size); }

void sq_vm_free(void *p, size_t size){	free(p); }
