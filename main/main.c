/* Project entry point.
 *
 * Everything reusable lives in components/ -- that is the actual deliverable of this
 * template (PLAN §4). Bring-up order is app_core's business, so this file stays empty
 * enough that a new project can add its own code here without first having to
 * understand, or accidentally reorder, the startup sequence.
 */
#include "app_core.h"
#include "esp_err.h"

void app_main(void)
{
    ESP_ERROR_CHECK(app_core_start());

    /* Project-specific code goes here. app_core_start() returns as soon as the template
     * is running; the components own their own tasks, so returning from app_main() is
     * fine and the idle task reclaims this stack. */
}
