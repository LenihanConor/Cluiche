"""inspector-publish-channel AC5: SimPU inspector data reaches a Main subscriber over the InspectorPublish stream
(the DebugServerPush stream is gone). EntityInspectorModule publishes entity.inspect periodically on SimPU."""


def test_entity_inspect_topic_arrives_over_the_inspector_publish_stream(dia_client):
    c = dia_client
    c.navigate_to("EntityTestStage")
    c.subscribe_topic("entity.inspect")
    payload = c.wait_for_topic("entity.inspect", timeout_s=15.0)
    assert payload, "entity.inspect arrived empty"
    c.navigate_to("Boot")

