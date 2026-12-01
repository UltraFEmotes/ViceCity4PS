/* Avoid the OpenOrbis SDL semaphore implementation while investigating a
 * suspected premature return from its thread-start wait. */
#include <SDL.h>
#include <orbis/libkernel.h>
#include <stdint.h>
#include <stdlib.h>

struct SDL_semaphore {
	uint32_t count;
};

SDL_sem *__wrap_SDL_CreateSemaphore(Uint32 initial)
{
	SDL_sem *sem = malloc(sizeof(*sem));
	if (!sem) {
		SDL_OutOfMemory();
		return NULL;
	}
	sem->count = initial;
	return sem;
}

void __wrap_SDL_DestroySemaphore(SDL_sem *sem)
{
	free(sem);
}

int __wrap_SDL_SemPost(SDL_sem *sem)
{
	if (!sem) return SDL_SetError("invalid semaphore");
	__atomic_fetch_add(&sem->count, 1, __ATOMIC_RELEASE);
	return 0;
}

int __wrap_SDL_SemTryWait(SDL_sem *sem)
{
	if (!sem) return SDL_SetError("invalid semaphore");
	uint32_t count = __atomic_load_n(&sem->count, __ATOMIC_ACQUIRE);
	while (count != 0) {
		if (__atomic_compare_exchange_n(&sem->count, &count, count - 1, 0,
		                                __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
			return 0;
	}
	return SDL_MUTEX_TIMEDOUT;
}

int __wrap_SDL_SemWaitTimeout(SDL_sem *sem, Uint32 timeout)
{
	if (!sem) return SDL_SetError("invalid semaphore");
	Uint32 waited = 0;
	for (;;) {
		int result = __wrap_SDL_SemTryWait(sem);
		if (result != SDL_MUTEX_TIMEDOUT) return result;
		if (timeout != SDL_MUTEX_MAXWAIT && waited >= timeout) return SDL_MUTEX_TIMEDOUT;
		sceKernelUsleep(1000);
		if (timeout != SDL_MUTEX_MAXWAIT) ++waited;
	}
}

int __wrap_SDL_SemWait(SDL_sem *sem)
{
	return __wrap_SDL_SemWaitTimeout(sem, SDL_MUTEX_MAXWAIT);
}

Uint32 __wrap_SDL_SemValue(SDL_sem *sem)
{
	return sem ? __atomic_load_n(&sem->count, __ATOMIC_ACQUIRE) : 0;
}
