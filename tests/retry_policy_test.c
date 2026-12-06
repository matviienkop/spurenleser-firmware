#include "retry_policy.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    retry_policy_t state={0};assert(retry_due(&state,0));
    const unsigned delays[]={120,240,480,960,1800,1800};
    uint64_t now=0;
    for(unsigned i=0;i<6;i++) {
        assert(retry_failed(&state,now,120,true)==delays[i]);
        assert(!retry_due(&state,state.next_us-1));assert(retry_due(&state,state.next_us));
        assert(retry_recovery_stage(&state)==(i==0?0:i==1?1:2));now=state.next_us;
    }
    retry_succeeded(&state,now,120);assert(!state.failures && !state.link_failures);
    assert(retry_recovery_stage(&state)==0);
    assert(retry_failed(&state,now,900,false)==900 && retry_recovery_stage(&state)==0);
    assert(retry_failed(&state,now,900,false)==1800 && retry_recovery_stage(&state)==0);
    assert(retry_after_sleep(&state,now,900000000)==900000000);
    assert(retry_after_sleep(&state,now,1800000000)==0);
    assert(retry_after_sleep(&state,state.next_us+1,1)==0);
    retry_succeeded(&state,0,120);assert(retry_after_sleep(&state,20000000,300000000)==0);
    puts("PASS: retry backoff, cap, server/link distinction, success reset and deep-sleep deadline");
}
