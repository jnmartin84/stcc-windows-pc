#include "model_resource.h"
#include <stdlib.h>

void stcc_free_model_data(StccModelResource *resource) {
    if (!resource)
        return;

    while (resource->parts) {
        StccModelPart *part = resource->parts;
        resource->parts = part->next;
        free(part->vertices);
        free(part->faces);
        free(part);
    }

    while (resource->textures) {
        StccModelTexture *image = resource->textures;
        resource->textures = image->next;
        free(image->pixels);
        free(image->palette);
        while (image) {
            StccModelTexture *next = image->other_size;
            free(image);
            image = next;
        }
    }

    free(resource->headers);
    free(resource->anchors);
    *resource = (StccModelResource){0};
}
