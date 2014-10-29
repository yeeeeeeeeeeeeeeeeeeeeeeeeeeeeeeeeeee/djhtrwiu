#include <linux/jiffies.h>

#include "tsemaphore.h"

/** Initializes the semaphore at a given value
 *
 * @param tsem the semaphore to initialize
 * @param val the initial value of the semaphore
 *
 */
int tsem_init(struct tsem_t *tsem, unsigned int val)
{
	init_waitqueue_head(&tsem->wait);
	atomic_set(&tsem->semval, val);
	return 0;
}

/** Destroy the semaphore
 *
 * @param tsem the semaphore to destroy
 */
void tsem_deinit(struct tsem_t *tsem)
{
}

/** Decreases the value of the semaphore. Blocks if the semaphore
 * value is zero. If the timeout is reached the function exits with
 * error ETIMEDOUT
 *
 * @param tsem the semaphore to decrease
 * @param timevalue the value of delay for the timeout
 */
int tsem_timed_down(struct tsem_t *tsem, unsigned int milli_seconds_delay)
{
	int ret;

	ret =
	    wait_event_timeout(tsem->wait, atomic_read(&tsem->semval) > 0,
			       msecs_to_jiffies(milli_seconds_delay));

	if (atomic_read(&tsem->semval) == 0) {
		if (ret == 0)
			ret = -ETIMEDOUT;
		else
			ret = -EINVAL;

		return ret;
	} else {
		atomic_dec(&tsem->semval);
		return 0;
	}
}

/** Decreases the value of the semaphore. Blocks if the semaphore
 * value is zero.
 *
 * @param tsem the semaphore to decrease
 */
void tsem_down(struct tsem_t *tsem)
{
	wait_event(tsem->wait, atomic_read(&tsem->semval) > 0);

	atomic_dec(&tsem->semval);
}

/** Increases the value of the semaphore
 *
 * @param tsem the semaphore to increase
 */
void tsem_up(struct tsem_t *tsem)
{
	atomic_inc(&tsem->semval);
	wake_up(&tsem->wait);
}

/** Reset the value of the semaphore
 *
 * @param tsem the semaphore to reset
 */
void tsem_reset(struct tsem_t *tsem)
{
	atomic_set(&tsem->semval, 0);
}

/** Read the semval
 *
 * @param tsem the semaphore to read
 */
unsigned int tsem_read(struct tsem_t *tsem)
{
	return atomic_read(&tsem->semval);
}
