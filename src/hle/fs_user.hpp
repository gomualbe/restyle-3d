// src/hle/fs_user.hpp
#ifndef FABSTYLE_HLE_FS_USER_HPP
#define FABSTYLE_HLE_FS_USER_HPP

#include <memory>

namespace fab {
namespace hle {

// The fs:USER service is created by install_fs; file and directory sessions
// are created by it as well.
class Service;

std::shared_ptr<Service> make_fs_user_service();

}  // namespace hle
}  // namespace fab

#endif  // FABSTYLE_HLE_FS_USER_HPP
