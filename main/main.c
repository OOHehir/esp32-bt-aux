/* Project entry point.
 *
 * Everything reusable lives in components/ -- that is the actual deliverable of this
 * template (PLAN §4). Bring-up order is app_core's business, so this file stays empty
 * enough that a new project can add its own code here without first having to
 * understand, or accidentally reorder, the startup sequence.
 */
#include "app_core.h"
#include "app_ota.h"
#include "bt_sink.h"
#include "esp_err.h"
#include "idle_update.h"

void app_main(void)
{
    ESP_ERROR_CHECK(app_core_start());

    /* an image whose Bluetooth sink does not come up is rolled back. */
    app_ota_set_project_selftest(bt_sink_ready);
    ESP_ERROR_CHECK(bt_sink_start());
    ESP_ERROR_CHECK(idle_update_start());
}
