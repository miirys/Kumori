#pragma once

#include <srtp2/srtp.h>

namespace kumori {

// The browser route's library shares this one, starts it when it needs it and shuts it down again
// once its last connection is gone. So it is started here before every use. When it is running
// already that is refused, and does no harm.
inline bool openSrtp(srtp_ctx_t** out, const srtp_policy_t& policy)
{
    srtp_init();
    return srtp_create(out, &policy) == srtp_err_status_ok;
}

} // namespace kumori
