#include "worker.h"

static unsigned added, done;
static void (*current_work)(unsigned number);
static void work_on(void);

#if defined(__EMSCRIPTEN__)

typedef int Signal;
static Signal more_to_do, all_done;
static void lock(void) {}
static void unlock(void) {}
static void wait_for(Signal* signal) { (void)signal; }
static void give(Signal* signal) { (void)signal; }
static int start_thread(void) { return 0; }

#elif defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef CONDITION_VARIABLE Signal;
static SRWLOCK guard = SRWLOCK_INIT;
static Signal more_to_do = CONDITION_VARIABLE_INIT, all_done = CONDITION_VARIABLE_INIT;
static void lock(void) { AcquireSRWLockExclusive(&guard); }
static void unlock(void) { ReleaseSRWLockExclusive(&guard); }
static void wait_for(Signal* signal) { SleepConditionVariableSRW(signal, &guard, INFINITE, 0); }
static void give(Signal* signal) { WakeConditionVariable(signal); }
static DWORD WINAPI thread_main(void* unused) { (void)unused; work_on(); return 0; }
static int start_thread(void)
{
   const HANDLE thread = CreateThread(NULL, 0, thread_main, NULL, 0, NULL);
   if (thread) CloseHandle(thread);
   return thread != NULL;
}

#else

#include <pthread.h>
typedef pthread_cond_t Signal;
static pthread_mutex_t guard = PTHREAD_MUTEX_INITIALIZER;
static Signal more_to_do = PTHREAD_COND_INITIALIZER, all_done = PTHREAD_COND_INITIALIZER;
static void lock(void) { pthread_mutex_lock(&guard); }
static void unlock(void) { pthread_mutex_unlock(&guard); }
static void wait_for(Signal* signal) { pthread_cond_wait(signal, &guard); }
static void give(Signal* signal) { pthread_cond_signal(signal); }
static void* thread_main(void* unused) { (void)unused; work_on(); return 0; }
static int start_thread(void)
{
   pthread_t thread;
   if (pthread_create(&thread, 0, thread_main, 0)) return 0;
   pthread_detach(thread);
   return 1;
}

#endif

static void work_on(void)
{
   lock();
   for (;;)
   {
      while (done == added) wait_for(&more_to_do);
      unlock();
      current_work(done);  // only this thread changes it
      lock();
      if (++done == added) give(&all_done);
   }
}

int worker_is_beside(void)
{
   static int is_started, is_beside;
   if (!is_started) is_started = 1, is_beside = start_thread();
   return is_beside;
}

void worker_add(void (*work)(unsigned number))
{
   lock();
   current_work = work;
   added++;
   unlock();
   if (worker_is_beside()) give(&more_to_do);
}

static void do_here(unsigned pieces)
{
   for (; pieces && done != added; pieces--, done++) current_work(done);
}

void worker_give_time(void)
{
   enum { PIECES = 4 };
   if (!worker_is_beside()) do_here(PIECES);
}

unsigned worker_done(void)
{
   lock();
   const unsigned count = done;
   unlock();
   return count;
}

void worker_wait(void)
{
   if (!worker_is_beside())
   {
      do_here(added - done);
      return;
   }
   lock();
   while (done != added) wait_for(&all_done);
   unlock();
}
