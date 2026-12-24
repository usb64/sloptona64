/* Forced into upstream's loaders of the race's data packs (Makefile): they read a file once, forward, which the packed
 * files allow (libdragon's mkasset; plain ones open too). */
#ifndef SLOPTONA64_PACKED_FOPEN_H
#define SLOPTONA64_PACKED_FOPEN_H
#include <stdio.h>
#include <asset.h>
#define fopen(path, mode) asset_fopen(path, NULL)
#endif
