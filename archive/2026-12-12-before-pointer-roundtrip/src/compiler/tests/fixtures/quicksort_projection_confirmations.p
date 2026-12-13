// Computation confirmations for the explicitly typed indexed projections.
// Each expected value/proof is independently constructed by the provider.
#import main;
#import expected;
#import tail_result;
#import tail_expected;
#import sized_head;
#import sized_tail;
#import sized_tail_expected;

head_confirmation := #Act main;
head_confirmation :: main == expected;
tail_confirmation := #Act tail_result;
tail_confirmation :: tail_result == tail_expected;
sized_head_confirmation := #Act sized_head;
sized_head_confirmation :: sized_head == expected;
sized_tail_confirmation := #Act sized_tail;
sized_tail_confirmation :: sized_tail == sized_tail_expected;
