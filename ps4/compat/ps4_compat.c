/* C library pieces OpenOrbis's libc lacks (ps4/README.md). */

/* thread_local objects with destructors register them through this (libc++abi's __cxa_thread_atexit). OpenOrbis's libc
 * doesn't have it; the destructors are not run at thread exit (the game's threads live as long as the app, and the PS4
 * ends an app by tearing it down) - as Ship of Harkinian's PS4 port does. */
int
__cxa_thread_atexit_impl(void (*dtor)(void *), void *obj, void *dso_symbol)
{
	(void)dtor;
	(void)obj;
	(void)dso_symbol;
	return 0;
}

/* The thread_local init function of OpenAL Soft's ALCcontext::sLocalContext (a plain pointer: nothing to initialise).
 * Code using the variable from other files references it weakly and calls it when it exists; left undefined, the weak
 * import stays in the executable and create-fself refuses it ("missing library for symbol"). */
void _ZTHN10ALCcontext13sLocalContextE(void) {}
