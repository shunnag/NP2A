/*
 * NP2A port layer: identification of the upstream NP2kai revision.
 *
 * Upstream's CMake build passes these as compiler definitions. Keep them in
 * step with the Vendor/NP2kai submodule; Scripts/check-upstream-sources fails
 * when NP2KAI_GIT_HASH does not match the submodule's HEAD.
 */

#ifndef NP2A_UPSTREAM_H
#define NP2A_UPSTREAM_H

#define NP2KAI_GIT_TAG	"0.86.0.22"
#define NP2KAI_GIT_HASH	"5939e0c"

#endif /* NP2A_UPSTREAM_H */
