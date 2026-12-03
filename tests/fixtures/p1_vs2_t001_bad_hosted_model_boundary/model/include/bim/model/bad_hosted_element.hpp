// Negative fixture for architecture rule R28 (HOSTED_MODEL_DOMAIN_BOUNDARY).
// This file is never compiled. A hosted-element model header that reaches the
// document layer, the dependency graph or the P0-T008 spike identity must be
// rejected.

#pragma once

#include "bim/document/document.hpp"
#include "bim/model/persistent_face_reference.hpp"

namespace bim::model {

// Forbidden: a hosted element that looks its host up in the Document and
// carries a kernel node id and the P0-T008 spike face identity.
struct BadHostedElement {
    ElementId id;
    const Document* document;
    NodeId kernel_node;
    FaceRole role;
};

}  // namespace bim::model
