#ifndef __TSEMAPHORE_H__
#define __TSEMAPHORE_H__

#include <linux/sched.h>

/** The structure contains the semaphore value, mutex and green light flag
 */
struct tsem_t {
	wait_queue_head_t wait;
	atomic_t semval;
};

/** Initializes the semaphore at a given value
 *
 * @param tsem the semaphore to initialize
 *
 * @param val the initial value of the semaphore
 */
int tsem_init(struct tsem_t *tsem, unsigned int val);

/** Destroy the semaphore
 *
 * @param tsem the semaphore to destroy
 */
void tsem_deinit(struct tsem_t *tsem);

/** Decreases the value of the semaphore. Blocks if the semaphore
 * value is zero.
 *
 * @param tsem the semaphore to decrease
 */
void tsem_down(struct tsem_t *tsem);

/** Decreases the value of the semaphore. Blocks if the semaphore
 * value is zero. If the timeout is reached the function exits with
 * error ETIMEDOUT
 *
 * @param tsem the semaphore to decrease
 * @param timevalue the value of delay for the timeout
 */
int tsem_timed_down(struct tsem_t *tsem, unsigned int milli_seconds_delay);

/** Increases the value of the semaphore
 *
 * @param tsem the semaphore to increase
 */
void tsem_up(struct tsem_t *tsem);

/** Reset the value of the semaphore
 *
 * @param tsem the semaphore to reset
 */
void tsem_reset(struct tsem_t *tsem);

/** Read the semval
 *
 * @param tsem the semaphore to read
 */
unsigned int tsem_read(struct tsem_t *tsem);

#endif
