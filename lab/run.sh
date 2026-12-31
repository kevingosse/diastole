#!/bin/bash
H=$(xcrun --show-sdk-path)/System/Library/Frameworks/ScreenCaptureKit.framework/Headers
grep -n -B14 "getCurrentProcessShareableContent" $H/SCShareableContent.h
sqlite3 "/Library/Application Support/com.apple.TCC/TCC.db" "select service, client, auth_value from access" 2>&1 | head -40
